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
            setDataSourceNative(prefs(appContext).getBoolean(PREF_FROM_ROM, true))
        }
    }

    private const val PREFS = "pokehub"
    private const val PREF_FROM_ROM = "dataFromRom"

    private fun prefs(context: Context) = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    /** Steigt, wenn sich die Daten der Seiten ändern (andere ROM geladen, Quelle umgeschaltet). */
    external fun dataRevision(): Long

    /**
     * Datenquelle der Seiten: [fromRom] = Werte, Attacken, Entwicklungen und Fundorte aus der geladenen ROM (Standard,
     * wichtig bei randomisierten Spielen), sonst Originaldaten. Die Wahl wird gespeichert.
     */
    fun setDataSource(context: Context, fromRom: Boolean) {
        prefs(context.applicationContext).edit().putBoolean(PREF_FROM_ROM, fromRom).apply()
        setDataSourceNative(fromRom)
    }

    /** Steigt bei jedem neuen Live-Stand – billig, zum Pollen. */
    external fun liveRevision(): Long

    /** Live-Stand als JSON (core/hub_views views::live): state, trainer, party, daycare, boxNames …, dazu game und data. */
    fun liveJson(): String = String(liveJsonBytes(), Charsets.UTF_8)

    /** Eine Box des Live-Stands (views::box): 30 Einträge, Pokémon oder null. Ohne Stand → [] */
    fun boxJson(box: Int): String = String(boxJsonBytes(box), Charsets.UTF_8)

    /** Steigt bei jedem neuen Run-Stand (Ereignis, Tod zurückgenommen) – zum Pollen neben [liveRevision]. */
    external fun runRevision(): Long

    /** Run: { summary: { dead, cap }, page: Run-Seite } – hängt an Run und Live-Stand. */
    fun runJson(): String = String(runJsonBytes(), Charsets.UTF_8)

    /** Protokoll für „Verlauf“ (älteste zuerst) – hängt nur am Run. */
    fun runLogJson(): String = String(runLogJsonBytes(), Charsets.UTF_8)

    /** Steigt bei Beginn und Ende eines Kampfs – billig, auch bei geschlossenem PokéHub pollbar. */
    external fun battleRevision(): Long

    /** Seite „Begegnungen“ (Erstbegegnung je Ort, gesperrte Arten, Urteil über den laufenden Wildkampf). */
    fun routesJson(): String = String(routesJsonBytes(), Charsets.UTF_8)

    /** Tod von Hand zurücknehmen ([key] = PID-TID-SID); wirkt beim nächsten Lesevorgang, dann steigt [runRevision]. */
    fun reviveMon(key: String) = reviveMonBytes(key.toByteArray(Charsets.UTF_8))

    /** Von Hand als tot markieren (Tote von vor der App, die der Grundstand für lebendig hält); wie [reviveMon]. */
    fun markDead(key: String) = markDeadBytes(key.toByteArray(Charsets.UTF_8))

    /**
     * Nachschlage-Ansicht aus dem Kern (core/hub_views views::call): [name] z. B. "types", "defenseProfile",
     * [argsJson] die Parameter als JSON-Objekt. Antwort JSON, bei Fehler { error }. Rechnet im aufrufenden Thread.
     */
    fun viewJson(name: String, argsJson: String = "{}"): String =
        String(viewJsonBytes(name.toByteArray(Charsets.UTF_8), argsJson.toByteArray(Charsets.UTF_8)), Charsets.UTF_8)

    private external fun setup(gameDataJson: ByteArray, filesDir: String)
    private external fun setDataSourceNative(fromRom: Boolean)
    private external fun liveJsonBytes(): ByteArray
    private external fun viewJsonBytes(name: ByteArray, argsJson: ByteArray): ByteArray
    private external fun boxJsonBytes(box: Int): ByteArray
    private external fun runJsonBytes(): ByteArray
    private external fun runLogJsonBytes(): ByteArray
    private external fun routesJsonBytes(): ByteArray
    private external fun reviveMonBytes(key: ByteArray)
    private external fun markDeadBytes(key: ByteArray)
}
