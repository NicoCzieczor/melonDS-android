package me.magnum.melonds.pokehub

import android.content.Context
import android.util.Log
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import org.json.JSONObject
import java.io.IOException
import kotlin.concurrent.thread

/**
 * PokéHub Emu: Zugang zu nuzlocke-core (C++, cpp/pokehub/PokeHubJNI.cpp). Die native Bibliothek lädt
 * MelonDSApplication. Alle Funktionen dürfen aus jedem Thread kommen und kehren sofort zurück.
 */
object PokeHubNative {
    private const val TAG = "PokeHub"
    private const val DATA_ASSET = "pt-original.json"

    /** Einmal beim App-Start: liest die Spieldaten (≈ 750 KB) im Hintergrund und übergibt sie mit filesDir an den Kern. */
    fun start(context: Context) {
        val appContext = context.applicationContext
        thread(name = "PokeHub-Setup") {
            val data = try {
                appContext.assets.open(DATA_ASSET).use { it.readBytes() }
            } catch (e: IOException) {
                Log.e(TAG, "Spieldaten fehlen ($DATA_ASSET)", e)
                ByteArray(0)
            }
            setup(data, appContext.filesDir.absolutePath)
        }
    }

    /** Steigt bei jedem neuen Live-Stand – billig, zum Pollen. */
    external fun liveRevision(): Long

    /** Live-Stand als JSON (core/hub_views views::live): state, trainer, party, daycare, boxNames …, dazu game. */
    fun liveJson(): String = String(liveJsonBytes(), Charsets.UTF_8)

    /**
     * Vorläufig (6c): schreibt jede Team-Änderung nach logcat („Team: Groudon Lv 70 (210/210), …“).
     * Beweist die Kette C++ → JNI → Kotlin; wird in 6e/6g durch die PokéHub-Seiten ersetzt.
     */
    fun logTeamChanges(scope: CoroutineScope) {
        scope.launch(Dispatchers.Default) {
            var seenRevision = -1L
            var lastLine = ""
            while (isActive) {
                val revision = liveRevision()
                if (revision != seenRevision) {
                    seenRevision = revision
                    val line = teamLine(JSONObject(liveJson()))
                    if (line != lastLine) {
                        lastLine = line
                        Log.i(TAG, line)
                    }
                }
                delay(1000)
            }
        }
    }

    private fun teamLine(live: JSONObject): String {
        val state = live.optString("state")
        val party = live.optJSONArray("party") ?: return "Live-Zustand: $state"
        val mons = (0 until party.length()).joinToString(", ") { i ->
            val m = party.getJSONObject(i)
            val nick = m.optString("nick")
            val species = m.optString("name")
            val name = if (nick.isNotEmpty() && !nick.equals(species, ignoreCase = true)) "$nick ($species)" else species
            val battle = if (m.optBoolean("fromBattle")) " [Kampf]" else ""
            "$name Lv ${m.optInt("level")} (${m.optInt("hp")}/${m.optInt("maxHp")})$battle"
        }
        val trainer = live.optJSONObject("trainer")
        val who = trainer?.let { "${it.optString("name")}, ${it.optInt("badges")} Orden, ${it.optString("playTime")} – " } ?: ""
        return "Team ($state): $who$mons"
    }

    private external fun setup(gameDataJson: ByteArray, filesDir: String)
    private external fun liveJsonBytes(): ByteArray
}
