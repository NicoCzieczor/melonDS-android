package me.magnum.melonds.pokehub

import android.content.Context
import android.util.Log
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

    /** Live-Stand als JSON (core/hub_views views::live): state, trainer, party, daycare, boxNames …, dazu game und data. */
    fun liveJson(): String = String(liveJsonBytes(), Charsets.UTF_8)

    /**
     * Nachschlage-Ansicht aus dem Kern (core/hub_views views::call): [name] z. B. "types", "defenseProfile",
     * [argsJson] die Parameter als JSON-Objekt. Antwort JSON, bei Fehler { error }. Rechnet im aufrufenden Thread.
     */
    fun viewJson(name: String, argsJson: String = "{}"): String =
        String(viewJsonBytes(name.toByteArray(Charsets.UTF_8), argsJson.toByteArray(Charsets.UTF_8)), Charsets.UTF_8)

    private external fun setup(gameDataJson: ByteArray, filesDir: String)
    private external fun liveJsonBytes(): ByteArray
    private external fun viewJsonBytes(name: ByteArray, argsJson: ByteArray): ByteArray
}
