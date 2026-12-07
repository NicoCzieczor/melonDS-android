package me.magnum.melonds.pokehub.ui

import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.waitForUpOrCancellation
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.DropdownMenu
import androidx.compose.material.DropdownMenuItem
import androidx.compose.material.Slider
import androidx.compose.material.SliderDefaults
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlin.math.roundToInt

// PokéHub Emu: Bedien-Bausteine der Rechner (QML Toggle, Stepper, Picker, Slider, MoreButton im Desktop-Fork)

/** Ein/Aus-Zeile: Text links, Schalter rechts, alles deckend. Antippen der ganzen Zeile schaltet um. */
@Composable
fun Toggle(label: String, checked: Boolean, onToggle: (Boolean) -> Unit, modifier: Modifier = Modifier, hint: String = "") {
    val shape = RoundedCornerShape(12.dp)
    Row(
        modifier = modifier
            .fillMaxWidth()
            .heightIn(min = 44.dp)
            .clip(shape)
            .background(HubColors.surface)
            .clickable { onToggle(!checked) }
            .padding(start = 14.dp, end = 12.dp, top = 8.dp, bottom = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(1.dp)) {
            Text(text = label, fontSize = 14.sp, fontWeight = FontWeight.Bold, color = HubColors.text)
            if (hint.isNotEmpty())
                Text(text = hint, fontSize = 12.sp, lineHeight = 16.sp, color = HubColors.muted)
        }
        Switch(checked)
    }
}

/** Der Schalter selbst (42 × 24, wie QML) */
@Composable
private fun Switch(checked: Boolean) {
    val track by animateColorAsState(if (checked) HubColors.accent else HubColors.line, tween(120), label = "switch")
    val thumbX by animateDpAsState(if (checked) 21.dp else 3.dp, tween(120, easing = FastOutSlowInEasing), label = "thumb")
    Box(
        modifier = Modifier
            .width(42.dp)
            .height(24.dp)
            .clip(RoundedCornerShape(12.dp))
            .background(track),
    ) {
        Box(
            modifier = Modifier
                .offset(x = thumbX, y = 3.dp)
                .size(18.dp)
                .clip(CircleShape)
                .background(if (checked) HubColors.accentText else Color(0xFFC9D2EA)),
        )
    }
}

/**
 * Zahl mit − und + (Level, Runde, Stufen, IV/EV). Gedrückt halten zählt schnell weiter. [step] z. B. 4 bei EVs,
 * [signed] zeigt „+2“ statt „2“ (Stufen).
 */
@Composable
fun Stepper(
    label: String,
    value: Int,
    from: Int,
    to: Int,
    onEdit: (Int) -> Unit,
    modifier: Modifier = Modifier,
    step: Int = 1,
    signed: Boolean = false,
) {
    val current by rememberUpdatedState(value)
    fun set(v: Int) = onEdit(v.coerceIn(from, to))

    Column(
        modifier = modifier
            .height(66.dp)
            .clip(RoundedCornerShape(12.dp))
            .background(HubColors.surface)
            .padding(8.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(2.dp),
    ) {
        Text(
            text = label.uppercase(),
            fontSize = 10.sp,
            fontWeight = FontWeight.Bold,
            letterSpacing = 0.6.sp,
            color = HubColors.muted,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
        )
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            StepButton("−", enabled = value > from) { set(current - step) }
            Text(
                text = if (signed && value > 0) "+$value" else value.toString(),
                fontSize = 18.sp,
                fontWeight = FontWeight.Black,
                color = HubColors.text,
                textAlign = TextAlign.Center,
                modifier = Modifier.weight(1f),
            )
            StepButton("+", enabled = value < to) { set(current + step) }
        }
    }
}

/**
 * Runder Knopf im Stepper. Antippen = ein Schritt beim Loslassen; gedrückt halten = nach 400 ms alle 80 ms ein
 * Schritt. Fängt der Finger an zu scrollen, passiert nichts (die Seite bekommt die Bewegung).
 */
@Composable
private fun StepButton(text: String, enabled: Boolean, onStep: () -> Unit) {
    val step by rememberUpdatedState(onStep)
    val isEnabled by rememberUpdatedState(enabled)
    val scope = rememberCoroutineScope()
    var pressed by remember { mutableStateOf(false) }

    Box(
        modifier = Modifier
            .size(32.dp)
            .clip(CircleShape)
            .background(if (pressed && enabled) HubColors.line else HubColors.cardBottom)
            .pointerInput(Unit) {
                awaitEachGesture {
                    awaitFirstDown()
                    if (!isEnabled)
                        return@awaitEachGesture
                    pressed = true
                    var repeated = false
                    val repeat = scope.launch {
                        delay(400)
                        while (isActive && isEnabled) {
                            repeated = true
                            step()
                            delay(80)
                        }
                    }
                    val up = waitForUpOrCancellation()
                    repeat.cancel()
                    pressed = false
                    if (up != null && !repeated) {
                        up.consume()
                        step()
                    }
                }
            },
        contentAlignment = Alignment.Center,
    ) {
        Text(
            text = text,
            fontSize = 18.sp,
            fontWeight = FontWeight.Bold,
            color = if (enabled) HubColors.text else HubColors.line,
        )
    }
}

/**
 * Auswahlliste im PokéHub-Stil (deckend, rund, kleiner Pfeil): [label] klein oben im Feld, darunter der gewählte
 * Eintrag. Die Liste klappt darunter auf, so breit wie das Feld.
 */
@Composable
fun <T> Picker(
    options: List<SegOption<T>>,
    current: T,
    onPick: (T) -> Unit,
    modifier: Modifier = Modifier,
    label: String = "",
) {
    var open by remember { mutableStateOf(false) }
    var width by remember { mutableStateOf(0.dp) }
    val density = LocalDensity.current
    val shape = RoundedCornerShape(12.dp)

    Box(modifier = modifier.fillMaxWidth()) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .height(44.dp)
                .onSizeChanged { width = with(density) { it.width.toDp() } }
                .clip(shape)
                .background(if (open) HubColors.surfaceHover else HubColors.surface)
                .border(1.dp, if (open) HubColors.accent else HubColors.surface, shape)
                .clickable(enabled = options.isNotEmpty()) { open = true }
                .padding(start = 14.dp, end = 30.dp),
            contentAlignment = Alignment.CenterStart,
        ) {
            Column {
                if (label.isNotEmpty()) {
                    Text(
                        text = label.uppercase(),
                        fontSize = 10.sp,
                        fontWeight = FontWeight.Bold,
                        letterSpacing = 0.6.sp,
                        color = HubColors.muted,
                    )
                }
                Text(
                    text = (options.firstOrNull { it.value == current } ?: options.firstOrNull())?.text ?: "",
                    fontSize = 13.sp,
                    fontWeight = FontWeight.Bold,
                    color = HubColors.text,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
        Text(
            text = "▾",
            fontSize = 14.sp,
            color = HubColors.muted,
            modifier = Modifier.align(Alignment.CenterEnd).padding(end = 14.dp),
        )
        DropdownMenu(
            expanded = open,
            onDismissRequest = { open = false },
            modifier = Modifier.width(width).background(HubColors.window),
        ) {
            options.forEach { o ->
                val on = o.value == current
                DropdownMenuItem(onClick = { onPick(o.value); open = false }) {
                    Text(
                        text = o.text,
                        fontSize = 14.sp,
                        fontWeight = if (on) FontWeight.Bold else FontWeight.Normal,
                        color = if (on) HubColors.accent else HubColors.text,
                    )
                }
            }
        }
    }
}

/** KP-Regler 1–100 % in der KP-Farbe. Gesperrt (Trugschlag): grau. */
@Composable
fun HpSlider(value: Int, onChange: (Int) -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true) {
    val color = hpColor(value)
    Slider(
        value = value.toFloat(),
        onValueChange = { onChange(it.roundToInt().coerceIn(1, 100)) },
        valueRange = 1f..100f,
        enabled = enabled,
        modifier = modifier.fillMaxWidth(),
        colors = SliderDefaults.colors(
            thumbColor = Color.White,
            activeTrackColor = color,
            inactiveTrackColor = HubColors.surface,
            disabledThumbColor = HubColors.line,
            disabledActiveTrackColor = HubColors.line,
            disabledInactiveTrackColor = HubColors.surface,
        ),
    )
}

/** Aufklapper für seltene Optionen (Nico: Optionen nicht alle offen zeigen): Text + ▾/▴ */
@Composable
fun MoreButton(text: String, open: Boolean, onClick: () -> Unit) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .height(40.dp)
            .clip(RoundedCornerShape(8.dp))
            .clickable(onClick = onClick),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            text = text,
            fontSize = 13.sp,
            fontWeight = FontWeight.Bold,
            color = HubColors.muted,
            modifier = Modifier.weight(1f),
        )
        Text(text = if (open) "▴" else "▾", fontSize = 14.sp, color = HubColors.muted)
    }
}

/** Kleiner runder Knopf in Akzentschrift („Ändern“, „Details“) */
@Composable
fun SmallButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    Box(
        modifier = modifier
            .height(32.dp)
            .clip(RoundedCornerShape(16.dp))
            .background(HubColors.surface)
            .clickable(onClick = onClick)
            .padding(horizontal = 14.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text = text, fontSize = 13.sp, fontWeight = FontWeight.Bold, color = HubColors.accent)
    }
}

/** Kleine Feld-Überschrift in einer Karte („KP des Gegners“, „Status“) */
@Composable
fun FieldLabel(text: String, modifier: Modifier = Modifier) {
    Text(text = text, fontSize = 13.sp, fontWeight = FontWeight.Bold, color = HubColors.muted, modifier = modifier)
}

/** Zwei Stepper (oder Stepper + Platz) nebeneinander, gleich breit – Kinder mit Modifier.weight(1f) */
@Composable
fun StepperRow(content: @Composable RowScope.() -> Unit) {
    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp), content = content)
}

/** Unsichtbarer Platzhalter in einer [StepperRow] */
@Composable
fun RowScope.EmptyCell() {
    Box(Modifier.weight(1f))
}
