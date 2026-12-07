package me.magnum.melonds.pokehub.ui

import androidx.compose.foundation.Image
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.requiredSize
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.isSpecified
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.Dp
import coil.compose.rememberAsyncImagePainter
import coil.request.ImageRequest
import kotlin.math.roundToInt

// PokéHub Emu: Pokémon-Bilder. Wie im Hub online geladen und auf dem Gerät zwischengespeichert (Coil) – Sprites
// liegen bewusst nicht im Repo. Adressen wie Theme.spriteUrl im Desktop-Fork.

private const val SPRITE_BASE = "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/versions/generation-iv/platinum/"

/**
 * Platin-Sprite (PokeAPI). [id]: Nummer oder Name aus dem Kern („392“, „10007“, „493-flying“, „201-b“).
 * [female]: weibliches Sprite (nur Grundform, 93 Pokémon). Leer → keine Adresse.
 */
fun spriteUrl(id: String, female: Boolean = false): String =
    if (id.isEmpty() || id == "0") "" else SPRITE_BASE + (if (female) "female/" else "") + id + ".png"

/** Item-Bild (Bälle) von PokeAPI, [key] = PokeAPI-Bezeichner („ultra-ball“) – wie Theme.itemSpriteUrl */
fun itemSpriteUrl(key: String): String =
    if (key.isEmpty()) "" else "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/items/$key.png"

/**
 * Pixelgrafik scharf: Das Bild wird in einem ganzzahligen Vielfachen seiner Größe gezeichnet (nächstes Vielfaches
 * zur Kastengröße, mindestens 1×), ohne Glätten, mittig im Kasten [box]. Ragt es über den Kasten, wird abgeschnitten
 * (Giratina füllt seinen Bildrahmen ganz aus) – nichts ragt in die Nachbarn.
 */
@Composable
fun PixelSprite(url: String, box: Dp, modifier: Modifier = Modifier) {
    val context = LocalContext.current
    val density = LocalDensity.current
    // Originalgröße laden: Coil soll nicht selbst skalieren, sonst wäre das Bild schon unscharf
    val request = remember(url) {
        ImageRequest.Builder(context).data(url.ifEmpty { null }).size(coil.size.Size.ORIGINAL).build()
    }
    val painter = rememberAsyncImagePainter(model = request, filterQuality = FilterQuality.None)
    val intrinsic = painter.intrinsicSize

    Box(modifier = modifier.size(box).clipToBounds(), contentAlignment = Alignment.Center) {
        if (intrinsic.isSpecified && intrinsic.width > 0f && intrinsic.height > 0f) {
            val boxPx = with(density) { box.toPx() }
            val scale = (boxPx / intrinsic.width).roundToInt().coerceAtLeast(1)
            Image(
                painter = painter,
                contentDescription = null,
                contentScale = ContentScale.FillBounds,
                modifier = Modifier.requiredSize(
                    with(density) { (intrinsic.width * scale).toDp() },
                    with(density) { (intrinsic.height * scale).toDp() },
                ),
            )
        } else {
            // lädt noch (oder kein Internet): leerer Platz, aber der Painter muss gezeichnet werden, damit er lädt
            Image(painter = painter, contentDescription = null, modifier = Modifier.size(box))
        }
    }
}
