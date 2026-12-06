package me.magnum.melonds.pokehub.ui

import androidx.compose.material.LocalContentColor
import androidx.compose.material.MaterialTheme
import androidx.compose.material.darkColors
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.unit.dp

/**
 * PokéHub Emu: Farben und Maße aller Seiten – dieselben Werte wie `src/nuzlocke/desktop/qml/Theme.qml` im Desktop-Fork,
 * damit die Windows-Vorschau und Android gleich aussehen. Änderungen immer an beiden Stellen.
 */
object HubColors {
    // Flächen (dunkles Navy wie die Hub-Handyseite)
    val bg = Color(0xFF0D0F2B)            // Hintergrund
    val window = Color(0xFF161838)        // Menüfenster / Karten
    val windowHover = Color(0xFF1E2150)
    val line = Color(0xFF2B2E5E)          // Ränder (deckend)
    // Deckende Flächen auf Karten (Nico: nichts halbtransparent, alles ganz gefüllt)
    val surface = Color(0xFF20234F)       // Kacheln, Knöpfe, Felder
    val surfaceHover = Color(0xFF2A2E63)
    val cardTop = Color(0xFF262952)       // Karten-Verlauf wie Hub .card, aber deckend
    val cardBottom = Color(0xFF191B42)
    val accentText = Color(0xFF0B1530)    // Schrift auf Akzentfläche

    // Schrift
    val text = Color(0xFFE0E8F9)
    val muted = Color(0xFF8899CC)

    // Akzente: Cyan für Bedienelemente, Gelb nur für kleine Hervorhebungen (nie für Knöpfe)
    val accent = Color(0xFF57D2FF)
    val highlight = Color(0xFFFFDA08)
    val warning = Color(0xFFFF9944)

    /** Deckende Mischung wie `Theme.tint` in QML: Farbe [c] mit Anteil [a] über der deckenden Grundfarbe [base]. */
    fun tint(base: Color, c: Color, a: Float): Color = lerp(base, c, a)
}

/** Maße (dp, entsprechen den logischen Pixeln der QML-Seiten) */
object HubDims {
    val pad = 16.dp
    val gap = 12.dp
    val radius = 16.dp
    val rowHeight = 68.dp
    val toolbarHeight = 56.dp
}

/**
 * Material-Rahmen in den PokéHub-Farben (dunkel), damit Textfelder, Ripple usw. passen. Material 2 wie der Rest der
 * App (Material 3 ist im Projekt nur als „adaptive“ eingebunden).
 */
@Composable
fun PokeHubTheme(content: @Composable () -> Unit) {
    val colors = darkColors(
        primary = HubColors.accent,
        primaryVariant = HubColors.accent,
        onPrimary = HubColors.accentText,
        secondary = HubColors.accent,
        onSecondary = HubColors.accentText,
        background = HubColors.bg,
        onBackground = HubColors.text,
        surface = HubColors.window,
        onSurface = HubColors.text,
    )
    MaterialTheme(colors = colors) {
        CompositionLocalProvider(LocalContentColor provides HubColors.text, content = content)
    }
}
