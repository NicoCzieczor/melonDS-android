package me.magnum.melonds.pokehub

import android.util.Log
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.intOrNull
import kotlinx.serialization.json.jsonArray
import okhttp3.Call
import okhttp3.Callback
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import java.io.IOException
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.TimeUnit

/**
 * PokéHub Emu, Duo (Phase 7c): das Netz für den Duo-Client im Kern ([DuoNative]). Der Kern sagt, was zu tun ist
 * (HTTP-Anfragen an Supabase, Realtime-WebSocket öffnen/senden/schließen), hier wird es mit OkHttp ausgeführt und die
 * Antwort zurückgemeldet. Gegenstück am PC: tools/pokehub/duo-partner.mjs (gleicher Ablauf mit fetch/WebSocket).
 *
 * Alles läuft auf EINEM Thread („PokeHub-Duo“): Takt, Antworten, Nachrichten. So bleibt die Reihenfolge der
 * WebSocket-Nachrichten erhalten, und der Kern bekommt nie zwei Aufrufe gleichzeitig. OkHttp ruft seine Callbacks auf
 * eigenen Threads auf – die reichen nur weiter.
 *
 * Der Takt (250 ms) läuft, solange ein Emulator-Bildschirm lebt ([start]/[stop] aus der EmulatorActivity) – auch bei
 * geschlossenem PokéHub und kurz im Hintergrund (Code per Messenger schicken → man bleibt online).
 */
object DuoTransport {
    private const val TAG = "PokeHub"
    private const val TICK_MS = 250L

    private val duo = Executors.newSingleThreadScheduledExecutor { Thread(it, "PokeHub-Duo").apply { isDaemon = true } }

    // Wie duo-partner.mjs: 15 s für eine Anfrage. Kein eigener Ping – der Kern schickt Phoenix-Heartbeats.
    private val http: OkHttpClient by lazy {
        OkHttpClient.Builder()
            .connectTimeout(10, TimeUnit.SECONDS)
            .readTimeout(15, TimeUnit.SECONDS)
            .callTimeout(15, TimeUnit.SECONDS)
            .build()
    }

    // Nur auf dem Duo-Thread benutzt
    private var users = 0
    private var ticker: ScheduledFuture<*>? = null
    private val calls = HashMap<Int, Call>()
    private val sockets = HashMap<Int, WebSocket>()

    /** Emulator-Bildschirm geöffnet: Takt an (zählt mit – ein neuer Bildschirm vor dem Ende des alten ist ok) */
    fun start() = post {
        users++
        if (ticker == null)
            ticker = duo.scheduleWithFixedDelay({ guarded { DuoNative.tick(System.currentTimeMillis()); drain() } }, 0, TICK_MS, TimeUnit.MILLISECONDS)
    }

    /** Emulator-Bildschirm zu: Takt aus und Verbindungen sauber schließen (Partner sieht „offline“ sofort) */
    fun stop() = post {
        users = maxOf(0, users - 1)
        if (users > 0)
            return@post
        ticker?.cancel(false)
        ticker = null
        for ((id, call) in calls.toMap()) {
            calls.remove(id)
            call.cancel()
            DuoNative.httpDone(id, 0, "")
        }
        for ((conn, socket) in sockets.toMap()) {
            sockets.remove(conn)
            socket.close(1000, null)
            DuoNative.wsClosed(conn)
        }
    }

    fun create() = post { DuoNative.create(); drain() }
    fun join(code: String) = post { DuoNative.join(code); drain() }
    fun leave() = post { DuoNative.leave(); drain() }
    fun clearError() = post { DuoNative.clearError(); drain() }

    /** Tod im Duo: als tot markieren / zurücknehmen (für beide Seiten) – eigenes über den Run, Partner per Auftrag */
    fun fateAction(act: String, a: String, b: String = "") = post {
        if (!DuoNative.fateAction(act, a, b))
            Log.w(TAG, "Tod im Duo – nichts zu tun: $act $a $b")
        drain()
    }

    /** Paar ändern (7d2) – Ergebnis wird gespeichert und geteilt; die Oberfläche sieht es über linksRevision */
    fun linkAction(act: String, a: String, b: String = "") = post {
        if (!DuoNative.linkAction(act, a, b))
            Log.w(TAG, "Paar ändern abgelehnt: $act $a $b")
        drain()
    }

    private fun post(block: () -> Unit) = duo.execute { guarded(block) }

    // Eine Ausnahme darf den Duo-Thread nie beenden (ein geplanter Takt würde sonst still aufhören)
    private inline fun guarded(block: () -> Unit) {
        try {
            block()
        } catch (e: Throwable) {
            Log.e(TAG, "Duo: Fehler im Netz-Thread", e)
        }
    }

    /** Alles ausführen, was der Kern gerade will */
    private fun drain() {
        val text = DuoNative.takeRequests()
        if (text == "[]")
            return
        val list = runCatching { Json.parseToJsonElement(text).jsonArray }.getOrNull() ?: return
        for (element in list) {
            val r = element as? JsonObject ?: continue
            when (r.text("k")) {
                "http" -> request(r)
                "wsOpen" -> openSocket(r.number("conn"), r.text("url"))
                "wsSend" -> sockets[r.number("conn")]?.send(r.text("text"))
                "wsClose" -> sockets.remove(r.number("conn"))?.close(1000, null)   // wie duo-partner.mjs: ohne Rückmeldung
            }
        }
    }

    private fun request(r: JsonObject) {
        val id = r.number("id")
        val method = r.text("method")
        val builder = Request.Builder().url(r.text("url"))
        (r["headers"] as? JsonArray)?.forEach { pair ->
            val p = pair as? JsonArray ?: return@forEach
            if (p.size == 2)
                builder.addHeader((p[0] as JsonPrimitive).content, (p[1] as JsonPrimitive).content)
        }
        // Content-Type steht in den Headern des Kerns – der Body selbst bringt keinen mit
        builder.method(method, if (method == "GET" || method == "HEAD") null else r.text("body").toByteArray(Charsets.UTF_8).toRequestBody(null))
        val call = http.newCall(builder.build())
        calls[id] = call
        call.enqueue(object : Callback {
            override fun onFailure(call: Call, e: IOException) = answer(id, call, 0, "")

            override fun onResponse(call: Call, response: Response) {
                val (status, body) = try {
                    response.use { it.code to it.body.string() }
                } catch (e: IOException) {
                    0 to ""
                }
                answer(id, call, status, body)
            }
        })
    }

    private fun answer(id: Int, call: Call, status: Int, body: String) = post {
        if (calls[id] !== call)
            return@post   // schon abgebrochen und gemeldet (stop)
        calls.remove(id)
        DuoNative.httpDone(id, status, body)
        drain()
    }

    private fun openSocket(conn: Int, url: String) {
        val request = try {
            Request.Builder().url(url).build()   // OkHttp versteht wss:// direkt
        } catch (e: IllegalArgumentException) {
            DuoNative.wsClosed(conn)
            return
        }
        val socket = http.newWebSocket(request, object : WebSocketListener() {
            override fun onOpen(webSocket: WebSocket, response: Response) = post {
                if (sockets[conn] === webSocket) {
                    DuoNative.wsOpened(conn)
                    drain()
                }
            }

            override fun onMessage(webSocket: WebSocket, text: String) = post {
                if (sockets[conn] === webSocket) {
                    DuoNative.wsMessage(conn, text)
                    drain()
                }
            }

            override fun onClosing(webSocket: WebSocket, code: Int, reason: String) {
                webSocket.close(1000, null)
                gone(webSocket)
            }

            override fun onClosed(webSocket: WebSocket, code: Int, reason: String) = gone(webSocket)

            override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) = gone(webSocket)

            private fun gone(webSocket: WebSocket) = post {
                if (sockets[conn] === webSocket) {
                    sockets.remove(conn)
                    DuoNative.wsClosed(conn)
                    drain()
                }
            }
        })
        sockets[conn] = socket
    }

    private fun JsonObject.text(key: String): String = (this[key] as? JsonPrimitive)?.content ?: ""
    private fun JsonObject.number(key: String): Int = (this[key] as? JsonPrimitive)?.intOrNull ?: 0
}
