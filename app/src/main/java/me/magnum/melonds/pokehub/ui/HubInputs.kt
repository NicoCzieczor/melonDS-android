package me.magnum.melonds.pokehub.ui

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsFocusedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

// PokéHub Emu: Eingabe-Bausteine (QML Segmented, SearchBox im Desktop-Fork)

/** Ein Teil des Umschalters */
data class SegOption<T>(val value: T, val text: String)

/**
 * Umschalter aus einem Stück (Formen, Attacken-Reiter, ♂/♀): gewählter Teil in Akzentfarbe, alles deckend.
 * [fill] = volle Breite, Platz nach Textlänge verteilt. Sonst natürliche Breite – passt die nicht in die verfügbare
 * Breite (Burmadame: drei lange Namen), werden die Teile gleich breit und schmaler statt über den Rand zu ragen.
 */
@Composable
fun <T> Segmented(
    options: List<SegOption<T>>,
    current: T,
    onPick: (T) -> Unit,
    modifier: Modifier = Modifier,
    fill: Boolean = false,
    height: Dp = 38.dp,
    partMinWidth: Dp = 96.dp,
) {
    val style = TextStyle(fontSize = 13.sp, fontWeight = FontWeight.Bold)
    val measurer = rememberTextMeasurer()
    val density = LocalDensity.current
    // natürliche Breite je Teil: Text + 28 dp, mindestens partMinWidth (wie QML naturalPart)
    val natural = remember(options, partMinWidth) {
        options.map { o ->
            val textWidth = with(density) { measurer.measure(o.text, style).size.width.toDp() }
            maxOf(partMinWidth, textWidth + 28.dp)
        }
    }
    val naturalTotal = natural.fold(8.dp) { sum, w -> sum + w }
    val pill = RoundedCornerShape(50)

    BoxWithConstraints(modifier) {
        val squeeze = !fill && naturalTotal > maxWidth
        Row(
            modifier = (if (fill || squeeze) Modifier.fillMaxWidth() else Modifier.width(naturalTotal))
                .height(height)
                .clip(pill)
                .background(HubColors.surface)
                .border(1.dp, HubColors.line, pill)
                .padding(4.dp),
        ) {
            options.forEachIndexed { i, o ->
                val on = o.value == current
                val color by animateColorAsState(if (on) HubColors.accent else HubColors.surface, tween(120), label = "seg")
                val size = when {
                    fill -> Modifier.weight(natural[i].value)
                    squeeze -> Modifier.weight(1f)
                    else -> Modifier.width(natural[i])
                }
                Box(
                    modifier = size
                        .fillMaxHeight()
                        .clip(pill)
                        .background(color)
                        .clickable { onPick(o.value) },
                    contentAlignment = Alignment.Center,
                ) {
                    Text(
                        text = o.text,
                        style = style,
                        color = if (on) HubColors.accentText else HubColors.muted,
                        textAlign = TextAlign.Center,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.padding(horizontal = if (squeeze) 4.dp else 0.dp),
                    )
                }
            }
        }
    }
}

/**
 * Suchfeld (Pokédex, später Fangrate/Schaden): fester Platzhalter, ✕ leert das Feld, [actionText] (z. B.
 * „Abbrechen“) zeigt rechts eine zusätzliche Aktion. Enter bzw. „Suchen“ auf der Tastatur → [onAccepted].
 * Solange das Feld den Fokus hat, bekommt das Spiel keine Tasten einer echten Tastatur ([hubTextInput]).
 */
@Composable
fun SearchBox(
    value: String,
    onValueChange: (String) -> Unit,
    placeholder: String,
    modifier: Modifier = Modifier,
    onAccepted: () -> Unit = {},
    actionText: String = "",
    onAction: () -> Unit = {},
    autoFocus: Boolean = false,
) {
    val controller = LocalHubController.current
    val keyboard = LocalSoftwareKeyboardController.current
    val focusRequester = remember { FocusRequester() }
    // „Ändern“ in der Pokémon-Auswahl: Feld erscheint und will sofort getippt werden
    if (autoFocus) {
        LaunchedEffect(Unit) {
            focusRequester.requestFocus()
            keyboard?.show()
        }
    }
    val interaction = remember { MutableInteractionSource() }
    val focused by interaction.collectIsFocusedAsState()
    val shape = RoundedCornerShape(23.dp)

    Row(
        modifier = modifier
            .fillMaxWidth()
            .height(46.dp)
            .clip(shape)
            .background(HubColors.surface)
            .border(if (focused) 2.dp else 1.dp, if (focused) HubColors.accent else HubColors.line, shape)
            .clickable(interactionSource = null, indication = null) {
                focusRequester.requestFocus()
                keyboard?.show()
            }
            .padding(start = 16.dp, end = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Text(text = "⌕", fontSize = 20.sp, color = HubColors.muted)
        Box(modifier = Modifier.weight(1f), contentAlignment = Alignment.CenterStart) {
            BasicTextField(
                value = value,
                onValueChange = onValueChange,
                singleLine = true,
                textStyle = TextStyle(fontSize = 15.sp, color = HubColors.text),
                cursorBrush = SolidColor(HubColors.accent),
                interactionSource = interaction,
                keyboardOptions = KeyboardOptions(autoCorrectEnabled = false, imeAction = ImeAction.Search),
                keyboardActions = KeyboardActions(onSearch = { onAccepted() }),
                modifier = Modifier
                    .fillMaxWidth()
                    .focusRequester(focusRequester)
                    .let { if (controller != null) it.hubTextInput(controller) else it },
            )
            if (value.isEmpty()) {
                Text(
                    text = placeholder,
                    fontSize = 15.sp,
                    color = HubColors.muted,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
        if (value.isNotEmpty()) {
            Text(
                text = "✕",
                fontSize = 14.sp,
                color = HubColors.muted,
                modifier = Modifier
                    .clip(RoundedCornerShape(50))
                    .clickable {
                        onValueChange("")
                        focusRequester.requestFocus()
                    }
                    .padding(8.dp),
            )
        }
        if (actionText.isNotEmpty()) {
            Text(
                text = actionText,
                fontSize = 12.sp,
                fontWeight = FontWeight.Bold,
                color = HubColors.muted,
                modifier = Modifier
                    .clip(RoundedCornerShape(8.dp))
                    .clickable(onClick = onAction)
                    .padding(8.dp),
            )
        }
    }
}
