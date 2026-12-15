package me.magnum.melonds.pokehub.ui

import android.graphics.drawable.BitmapDrawable
import androidx.compose.runtime.Composable
import androidx.compose.runtime.State
import androidx.compose.runtime.produceState
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.platform.LocalContext
import coil.imageLoader
import coil.request.ImageRequest
import coil.request.SuccessResult
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import me.magnum.melonds.pokehub.PokeHubNative

// PokéHub Emu: Daten für die Seiten (Kern-Ansichten, Typen, Typ-Grafik) und Farben, die von Werten abhängen.
// Vorlage: Theme.qml im Desktop-Fork – Werte dort und hier gleich halten.

/**
 * Ansicht aus dem Kern ([PokeHubNative.viewJson]), im Hintergrund gerechnet. Neue [args] oder andere Daten (ROM/Original,
 * [HubInfo.revision]) → neu rechnen; bis das Ergebnis da ist, bleibt das alte stehen (kein Flackern). null = noch nie.
 */
@Composable
fun rememberView(name: String, args: JsonObject = EMPTY): State<JsonElement?> =
    produceState<JsonElement?>(initialValue = null, name, args, LocalHubInfo.current.revision) {
        value = withContext(Dispatchers.Default) {
            runCatching { Json.parseToJsonElement(PokeHubNative.viewJson(name, args.toString())) }.getOrNull()
        }
    }

val EMPTY = JsonObject(emptyMap())

/** Ein Typ aus der Kern-Ansicht „types“ */
data class HubType(val id: Int, val key: String, val de: String)

/** Alle echten Typen (ohne „???“), in der PokéHub-Seite einmal geladen */
val LocalHubTypes = staticCompositionLocalOf<List<HubType>> { emptyList() }

fun parseTypes(json: JsonElement?): List<HubType> =
    (json as? JsonArray)?.mapNotNull { e ->
        val o = e as? JsonObject ?: return@mapNotNull null
        HubType(o.int("id"), o.str("key"), o.str("de"))
    } ?: emptyList()

fun List<HubType>.nameOf(id: Int): String = firstOrNull { it.id == id }?.de ?: ""

/**
 * Welche Daten die Seiten zeigen („Platin“, „Daten aus dem Spiel“) – aus dem Live-JSON (data). [revision] steigt bei
 * jedem Wechsel der Daten (andere ROM, Quelle umgeschaltet). [generation], [speciesCount], [spriteBase]: Regeln,
 * Anzahl Arten und Sprite-Ordner des angezeigten Spiels (Platin 4/493/Platin-Sprites, S2/W2 5/649/S/W-Sprites).
 */
data class HubInfo(
    val gameName: String,
    val dataLabel: String,
    val revision: Long = 0,
    val generation: Int = 4,
    val speciesCount: Int = 0,
    val spriteBase: String = "",
)

val LocalHubInfo = staticCompositionLocalOf { HubInfo("", "") }

// ── Typ-Grafik ────────────────────────────────────────────────────────────────────────────────────────────────────

/**
 * Typ-Symbole: Grafik der Hub-Webseite (WebP mit Transparenz, trotz .png), 5 × 4 Felder à 216 × 239 px. Wird über
 * Coil geladen und auf dem Gerät zwischengespeichert – liegt bewusst nicht im Repo.
 */
const val TYPE_SHEET_URL = "https://nicoczieczor.github.io/Pokemon-Hub/Typrechner/Types.png"

/** Lage je Typ in der Grafik: Spalte, Zeile, Mitte x, Mitte y (aus Hub Typrechner/app.js, wie Theme.typeIcons) */
val TYPE_ICONS: List<FloatArray> = listOf(
    floatArrayOf(4f, 0f, 104.5f, 110f),   // Normal
    floatArrayOf(0f, 1f, 114f, 108f),     // Kampf
    floatArrayOf(1f, 2f, 105f, 102f),     // Flug
    floatArrayOf(2f, 3f, 118.9f, 95.8f),  // Gift (magenta Totenkopf)
    floatArrayOf(0f, 3f, 108f, 96.5f),    // Boden
    floatArrayOf(1f, 3f, 104f, 94f),      // Gestein
    floatArrayOf(0f, 2f, 111f, 102.5f),   // Käfer
    floatArrayOf(2f, 2f, 114f, 101.5f),   // Geist
    floatArrayOf(2f, 1f, 113.5f, 108f),   // Stahl
    floatArrayOf(1f, 0f, 103.5f, 111f),   // Feuer
    floatArrayOf(2f, 0f, 115f, 110.5f),   // Wasser
    floatArrayOf(0f, 0f, 115f, 109f),     // Pflanze
    floatArrayOf(3f, 0f, 112f, 111f),     // Elektro
    floatArrayOf(3f, 2f, 112.8f, 102.7f), // Psycho (rosa Spirale)
    floatArrayOf(3f, 3f, 116f, 95.5f),    // Eis
    floatArrayOf(3f, 1f, 112f, 108f),     // Drache
    floatArrayOf(1f, 1f, 106f, 107f),     // Unlicht
    floatArrayOf(4f, 3f, 104f, 96f),      // ??? (Mitte geschätzt)
)

/** Die Typ-Grafik als Bild, null solange sie lädt oder ohne Internet (dann zeigt TypeIcon einen Kreis in Typfarbe) */
val LocalTypeSheet = staticCompositionLocalOf<ImageBitmap?> { null }

@Composable
fun rememberTypeSheet(): State<ImageBitmap?> {
    val context = LocalContext.current
    return produceState<ImageBitmap?>(initialValue = null) {
        val request = ImageRequest.Builder(context)
            .data(TYPE_SHEET_URL)
            .allowHardware(false)   // wir schneiden Ausschnitte heraus → normales Bitmap
            .build()
        val result = context.imageLoader.execute(request)
        value = ((result as? SuccessResult)?.drawable as? BitmapDrawable)?.bitmap?.asImageBitmap()
    }
}

// ── Farben, die von Werten abhängen (wie Theme.qml) ──────────────────────────────────────────────────────────────

object HubTypeColors {
    // Typfarben = Kreisfarbe des jeweiligen Typ-Symbols in Types.png. Reihenfolge 0 Normal … 16 Unlicht, 17 ???
    private val colors = listOf(
        0xFFEEECE1, 0xFFD84F19, 0xFFBAA6FC, 0xFFCC49E2, 0xFFE5BA60, 0xFFB47307, 0xFF9BCE2F, 0xFF6C3ECA, 0xFF9BA1A8,
        0xFFEB2E26, 0xFF0784E7, 0xFF21A34C, 0xFFF4E411, 0xFFFD509A, 0xFF87DBEC, 0xFFCCB001, 0xFF1F495F, 0xFF68A190,
    ).map { Color(it) }

    fun of(type: Int): Color = colors.getOrElse(type) { Color(0xFF888888) }
}

/** Schrift auf einer farbigen Fläche: dunkel auf hellen Farben (Elektro, Eis …), sonst weiß */
fun onColor(c: Color): Color =
    if (0.299f * c.red + 0.587f * c.green + 0.114f * c.blue > 0.6f) Color(0xFF111827) else Color.White

/** Multiplikator-Farben wie im Hub (Typrechner/style.css .m4 … .m0) */
fun multColor(m: Double): Color = Color(
    when {
        m >= 4 -> 0xFFFF5555
        m >= 2 -> 0xFFFF9944
        m >= 1 -> 0xFFA9ABC2
        m >= 0.5 -> 0xFF40C8CC
        m > 0 -> 0xFF68B0F5
        else -> 0xFF8A8AA0
    }
)

fun multText(m: Double): String = when {
    m >= 4 -> "×4"
    m >= 2 -> "×2"
    m >= 1 -> "×1"
    m >= 0.5 -> "×½"
    m > 0 -> "×¼"
    else -> "×0"
}

/** Fangchance wie im Hub (Catchrate probColor) */
fun probColor(p: Double): Color = Color(
    when {
        p >= 1 -> 0xFF50E880
        p >= 0.5 -> 0xFF80E060
        p >= 0.2 -> 0xFFFFDA08
        p >= 0.05 -> 0xFFF09040
        else -> 0xFFF05050
    }
)

/** KP in Prozent wie im Hub (hpTextColor): grün > 50, gelb > 20, sonst rot */
fun hpColor(percent: Int): Color = hpColor(percent.toDouble())

fun hpColor(percent: Double): Color = Color(
    when {
        percent > 50 -> 0xFF50E880
        percent > 20 -> 0xFFFFDA08
        else -> 0xFFF05050
    }
)

// Team-Seite (Theme.qml): K.O. und tot (bleibt tot, dunkler als K.O.)
val FaintRed = Color(0xFFF05050)
val DeadRed = Color(0xFFB0384C)

/** Status-Plakette wie Theme.statusColor */
fun statusColor(label: String): Color = Color(
    when (label) {
        "☠ TOT" -> 0xFF6E2232
        "K.O." -> 0xFFF05050
        "PAR" -> 0xFFC9B02E
        "GIF" -> 0xFFA050C0
        "BRT" -> 0xFFE06030
        "GFR" -> 0xFF60B0E0
        else -> 0xFF8090A0
    }
)

/** Wie Qt.darker/Qt.lighter: Helligkeit (HSV-Wert) durch bzw. mal [factor] */
fun Color.darker(factor: Float): Color = scaleValue(1f / factor)
fun Color.lighter(factor: Float): Color = scaleValue(factor)

private fun Color.scaleValue(f: Float): Color {
    val hsv = FloatArray(3)
    android.graphics.Color.colorToHSV(toArgb(), hsv)
    hsv[2] = (hsv[2] * f).coerceIn(0f, 1f)
    return Color(android.graphics.Color.HSVToColor(hsv))
}
