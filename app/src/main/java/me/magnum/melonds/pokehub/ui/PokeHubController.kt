package me.magnum.melonds.pokehub.ui

import android.os.SystemClock
import androidx.annotation.DrawableRes
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import kotlinx.serialization.json.JsonObject
import me.magnum.melonds.R

/** Seiten von PokéHub. [step] = Ausbaustufe, in der die Seite kommt (nur für den Platzhalter). */
enum class HubPage(val title: String, @DrawableRes val icon: Int, val step: String) {
    HOME("", R.drawable.pokehub_ic_catch, ""),
    TEAM("Team", R.drawable.pokehub_ic_team, "6g"),
    RUN("Run", R.drawable.pokehub_ic_run, "6g"),
    HISTORY("Verlauf", R.drawable.pokehub_ic_history, "6g"),
    POKEDEX("Pokédex", R.drawable.pokehub_ic_pokedex, "6f"),
    TYPES("Typen", R.drawable.pokehub_ic_types, "6f"),
    CATCH("Fangrate", R.drawable.pokehub_ic_catch, "6f"),
    DAMAGE("Schaden", R.drawable.pokehub_ic_damage, "6f"),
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
    val stack = mutableStateListOf(HubPage.HOME)

    /** Letzter Live-Stand aus dem Kern (PokeHubNative.liveJson), null = noch nicht gelesen */
    var live by mutableStateOf<JsonObject?>(null)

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
        isOpen = !isOpen
    }

    fun onButtonReleased() {
        buttonHeld = false
    }

    fun open(page: HubPage) {
        if (page != HubPage.HOME)
            stack.add(page)
    }

    /** Zurück-Geste / Pfeil: eine Seite zurück, auf der Startseite zurück zum Spiel */
    fun back() {
        if (stack.size > 1)
            stack.removeAt(stack.lastIndex)
        else
            close()
    }

    fun close() {
        isOpen = false
    }
}
