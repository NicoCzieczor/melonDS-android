package me.magnum.melonds.pokehub.ui

import android.os.SystemClock
import androidx.annotation.DrawableRes
import androidx.compose.foundation.ScrollState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import me.magnum.melonds.R

/** Seiten von PokéHub (Titel in der Kopfzeile, Symbol auf der Startseite) */
enum class HubPage(val title: String, @DrawableRes val icon: Int) {
    HOME("", R.drawable.pokehub_ic_catch),
    TEAM("Team", R.drawable.pokehub_ic_team),
    RUN("Run", R.drawable.pokehub_ic_run),
    HISTORY("Verlauf", R.drawable.pokehub_ic_history),
    POKEDEX("Pokédex", R.drawable.pokehub_ic_pokedex),
    POKEMON("", R.drawable.pokehub_ic_pokedex),     // Detailseite, Titel = Name des Pokémon
    TYPES("Typen", R.drawable.pokehub_ic_types),
    CATCH("Fangrate", R.drawable.pokehub_ic_catch),
    DAMAGE("Schaden", R.drawable.pokehub_ic_damage),
    DUO("Duo", R.drawable.pokehub_ic_duo),
    ROUTES("Begegnungen", R.drawable.pokehub_ic_routes),
}

/**
 * Eine geöffnete Seite im Stapel. Hält den Zustand der Seite (Auswahl, Scroll-Lage), solange sie im Stapel liegt –
 * auch wenn PokéHub zwischendurch geschlossen wird (wie die Seiten im Windows-Fenster, das nur versteckt wird).
 * Zurück (Seite vom Stapel) wirft den Zustand weg.
 */
class HubEntry(val page: HubPage, val arg: Int = 0) {
    private val states = HashMap<String, Any>()

    /** Titel in der Kopfzeile – Seiten mit wechselndem Titel (Pokémon-Seite: Name) setzen ihn selbst */
    var title by mutableStateOf(page.title)

    /** Zustand der Seite: beim ersten Aufruf mit [create] angelegt, danach immer derselbe. Nur aus dem UI-Thread. */
    @Suppress("UNCHECKED_CAST")
    fun <T : Any> state(key: String, create: () -> T): T = states.getOrPut(key, create) as T

    val scroll: ScrollState get() = state("scroll") { ScrollState(0) }
}

/**
 * PokéHub Emu: Zustand der PokéHub-Seiten in der EmulatorActivity (offen/zu, Seitenstapel, letzter Live-Stand).
 * Lebt so lange wie die Activity – Schließen und wieder Öffnen landet auf derselben Seite (wie das Windows-Fenster).
 * Nur aus dem UI-Thread benutzen.
 */
class PokeHubController {
    var isOpen by mutableStateOf(false)
        private set

    /** Seitenstapel, unten immer die Startseite */
    val stack = mutableStateListOf(HubEntry(HubPage.HOME))

    /** Letzter Live-Stand aus dem Kern (PokeHubNative.liveJson), null = noch nicht gelesen */
    var live by mutableStateOf<JsonObject?>(null)

    /** Zählt jeden neuen Live-Stand – Seiten, die selbst nachladen (Boxen), hängen daran */
    var liveCount by mutableLongStateOf(0L)

    /** Run aus dem Kern (PokeHubNative.runJson): { summary: { dead, cap }, page: Run-Seite }, null = noch nicht gelesen */
    var run by mutableStateOf<JsonObject?>(null)

    /** Protokoll für „Verlauf“ (PokeHubNative.runLogJson), älteste zuerst */
    var runLog by mutableStateOf<JsonArray?>(null)

    /** Seite „Begegnungen“ (PokeHubNative.routesJson): Erstbegegnung je Ort, gesperrte Arten, laufender Kampf */
    var routes by mutableStateOf<JsonObject?>(null)

    /** Duo-Seite aus dem Kern (DuoNative.pageJson): { status, mySlot, me, partner }, null = noch nicht gelesen */
    var duo by mutableStateOf<JsonObject?>(null)

    /** Soul-Link-Paare (DuoNative.linksJson): { todo, pairs, sections, ignored }, null = keine Session/kein Partner */
    var duoLinks by mutableStateOf<JsonObject?>(null)

    /**
     * Ein Textfeld in PokéHub hat den Fokus → Tasten einer echten Tastatur gehören dem Textfeld, nicht dem Spiel
     * (EmulatorActivity.dispatchKeyEvent). Controller-Tasten gehen weiter ans Spiel.
     */
    var textInputFocused by mutableStateOf(false)

    private var buttonHeld = false
    private var buttonPressedAt = 0L

    /**
     * PokéHub-Taste (Bildschirmknopf oder Controller) gedrückt: öffnen bzw. schließen. Gehaltene Controller-Tasten
     * schicken wiederholt „gedrückt“ – erst nach dem Loslassen zählt der nächste Druck (Notfall: nach 2 s auch so).
     */
    fun onButtonPressed() {
        val now = SystemClock.uptimeMillis()
        if (buttonHeld && now - buttonPressedAt < 2000)
            return
        buttonHeld = true
        buttonPressedAt = now
        if (isOpen) close() else isOpen = true
    }

    fun onButtonReleased() {
        buttonHeld = false
    }

    /** Seite öffnen; [arg] = Parameter der Seite (Pokémon-Seite: Nationaldex-Nr.) */
    fun open(page: HubPage, arg: Int = 0) {
        if (page != HubPage.HOME)
            push(HubEntry(page, arg))
    }

    /** Fertigen Eintrag öffnen – für Seiten, die mit vorbelegtem Zustand starten (Pokémon-Seite mit Form aus dem Team) */
    fun push(entry: HubEntry) {
        stack.add(entry)
        textInputFocused = false
    }

    /** Zurück-Geste / Pfeil: eine Seite zurück, auf der Startseite zurück zum Spiel */
    fun back() {
        if (stack.size > 1) {
            stack.removeAt(stack.lastIndex)
            textInputFocused = false
        } else {
            close()
        }
    }

    fun close() {
        isOpen = false
        textInputFocused = false
    }
}
