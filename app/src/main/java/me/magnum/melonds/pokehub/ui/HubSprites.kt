package me.magnum.melonds.pokehub.ui

import androidx.compose.foundation.Image
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.requiredSize
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.isSpecified
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.graphics.ColorMatrix
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.Dp
import coil.compose.AsyncImagePainter
import coil.compose.rememberAsyncImagePainter
import coil.request.ImageRequest
import kotlin.math.roundToInt

// PokéHub Emu: Pokémon-Bilder. Wie im Hub online geladen und auf dem Gerät zwischengespeichert (Coil) – Sprites
// liegen bewusst nicht im Repo. Adressen wie Theme.spriteUrl/iconUrl/badgeUrl im Desktop-Fork.

private const val SPRITE_BASE = "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/versions/generation-iv/platinum/"
private const val ICON_BASE = "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/versions/generation-vii/icons/"

/**
 * Platin-Sprite (PokeAPI). [id]: Nummer oder Name aus dem Kern („392“, „10007“, „493-flying“, „201-b“).
 * [female]: weibliches Sprite (nur Grundform, 93 Pokémon). Leer → keine Adresse.
 */
fun spriteUrl(id: String, female: Boolean = false): String =
    if (id.isEmpty() || id == "0") "" else SPRITE_BASE + (if (female) "female/" else "") + id + ".png"

/**
 * Kleines Pokémon-Symbol wie im Team-Menü (PokeAPI generation-vii/icons, 40 × 30 px). [id] wie bei [spriteUrl],
 * „egg“ = Ei. Formen ohne eigenes Symbol → Grundform als Ersatz ([PixelSprite] fallbackUrl).
 */
fun iconUrl(id: String): String = if (id.isEmpty() || id == "0") "" else "$ICON_BASE$id.png"

/** Orden-Bild (PokeAPI sprites/badges, Platin = 25 + Bit) – wie Theme.badgeUrl */
fun badgeUrl(bit: Int): String =
    if (bit in 0..7) "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/badges/${25 + bit}.png" else ""

/** Item-Bild (Bälle) von PokeAPI, [key] = PokeAPI-Bezeichner („ultra-ball“) – wie Theme.itemSpriteUrl */
fun itemSpriteUrl(key: String): String =
    if (key.isEmpty()) "" else "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/items/$key.png"

/**
 * Graustufen wie QML MultiEffect { saturation: -1; brightness }: [brightness] -1 … 1 wird auf jede Farbe addiert.
 * K.O./Tote: -0,15, fehlende Orden: -0,4.
 */
fun greyFilter(brightness: Float): ColorFilter {
    val o = brightness * 255f
    return ColorFilter.colorMatrix(
        ColorMatrix(
            floatArrayOf(
                0.213f, 0.715f, 0.072f, 0f, o,
                0.213f, 0.715f, 0.072f, 0f, o,
                0.213f, 0.715f, 0.072f, 0f, o,
                0f, 0f, 0f, 1f, 0f,
            )
        )
    )
}

val GreyFaint = greyFilter(-0.15f)
val GreyMissing = greyFilter(-0.4f)

/** Pixelgrafik scharf in einem quadratischen Kasten – siehe die Fassung mit Breite und Höhe */
@Composable
fun PixelSprite(url: String, box: Dp, modifier: Modifier = Modifier, fallbackUrl: String = "", filter: ColorFilter? = null) =
    PixelSprite(url, box, box, modifier, fallbackUrl, filter)

/**
 * Pixelgrafik scharf: Das Bild wird in einem ganzzahligen Vielfachen seiner Größe gezeichnet (nächstes Vielfaches
 * zur Kastenbreite, mindestens 1×), ohne Glätten, mittig im Kasten [width] × [height]. Ragt es über den Kasten, wird
 * abgeschnitten (Giratina füllt seinen Bildrahmen ganz aus) – nichts ragt in die Nachbarn.
 * [fallbackUrl]: wird geladen, falls [url] nicht geht (Form ohne eigenes Symbol). [filter]: z. B. [GreyFaint].
 */
@Composable
fun PixelSprite(
    url: String,
    width: Dp,
    height: Dp,
    modifier: Modifier = Modifier,
    fallbackUrl: String = "",
    filter: ColorFilter? = null,
) {
    val context = LocalContext.current
    val density = LocalDensity.current
    var current by remember(url) { mutableStateOf(url) }
    // Originalgröße laden: Coil soll nicht selbst skalieren, sonst wäre das Bild schon unscharf
    val request = remember(current) {
        ImageRequest.Builder(context).data(current.ifEmpty { null }).size(coil.size.Size.ORIGINAL).build()
    }
    val painter = rememberAsyncImagePainter(model = request, filterQuality = FilterQuality.None)
    if (painter.state is AsyncImagePainter.State.Error && fallbackUrl.isNotEmpty() && current != fallbackUrl)
        SideEffect { current = fallbackUrl }
    val intrinsic = painter.intrinsicSize

    Box(modifier = modifier.size(width, height).clipToBounds(), contentAlignment = Alignment.Center) {
        if (intrinsic.isSpecified && intrinsic.width > 0f && intrinsic.height > 0f) {
            val boxPx = with(density) { width.toPx() }
            val scale = (boxPx / intrinsic.width).roundToInt().coerceAtLeast(1)
            Image(
                painter = painter,
                contentDescription = null,
                contentScale = ContentScale.FillBounds,
                colorFilter = filter,
                modifier = Modifier.requiredSize(
                    with(density) { (intrinsic.width * scale).toDp() },
                    with(density) { (intrinsic.height * scale).toDp() },
                ),
            )
        } else {
            // lädt noch (oder kein Internet): leerer Platz, aber der Painter muss gezeichnet werden, damit er lädt
            Image(painter = painter, contentDescription = null, modifier = Modifier.size(width, height))
        }
    }
}
