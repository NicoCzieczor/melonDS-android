package me.magnum.melonds.pokehub.ui

import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.LinearOutSlowInEasing
import androidx.compose.animation.core.animate
import androidx.compose.animation.core.tween
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.input.nestedscroll.NestedScrollConnection
import androidx.compose.ui.input.nestedscroll.NestedScrollSource
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.Velocity
import androidx.compose.ui.unit.dp
import kotlin.math.roundToInt

/**
 * PokéHub Emu: Schublade von unten (Team-Details 6g1, Soul-Link-Paare 7d2). Eigene Lösung statt Material-BottomSheet:
 * Tippen daneben und die Zurück-Geste schließen, runterziehen schließt (Nico, 6g1), kein Schleier dahinter (nichts
 * halbtransparent) – stattdessen ein klarer Rand. Kein Dialog-Fenster, damit das Spiel darunter ungestört weiterläuft.
 */
@Stable
class HubSheetState {
    var open by mutableStateOf(false)
        private set
    var drag by mutableFloatStateOf(0f)                // wie weit die Schublade gerade nach unten gezogen ist (px)
    var scroll by mutableStateOf(ScrollState(0))
        private set

    fun show() {
        scroll = ScrollState(0)
        drag = 0f
        open = true
    }

    fun hide() {
        open = false
    }

    /** Inhalt ausgetauscht (z. B. Partner-Auswahl statt Knöpfe) → wieder oben anfangen */
    fun scrollToTop() {
        scroll = ScrollState(0)
    }
}

/**
 * Schublade in einer Seite (BoxScope der Seite, damit sie unten andockt). [visible] = offen und Inhalt da;
 * [onDismiss] wird bei Tippen daneben, Zurück und Runterziehen gerufen (muss [HubSheetState.hide] aufrufen).
 * Der Inhalt darf eigene BackHandler haben – die kommen später und gewinnen (z. B. „Zurück zu den Knöpfen“).
 */
@Composable
fun BoxScope.HubSheet(
    sheet: HubSheetState,
    visible: Boolean,
    maxHeight: Dp,
    onDismiss: () -> Unit,
    content: @Composable ColumnScope.() -> Unit,
) {
    BackHandler(enabled = sheet.open) { onDismiss() }
    if (sheet.open) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .pointerInput(Unit) { detectTapGestures { onDismiss() } }
        )
    }
    AnimatedVisibility(
        visible = sheet.open && visible,
        modifier = Modifier.align(Alignment.BottomCenter),
        enter = slideInVertically(tween(180, easing = LinearOutSlowInEasing)) { it },
        exit = slideOutVertically(tween(140, easing = FastOutSlowInEasing)) { it },
    ) {
        val c = HubColors
        val shape = RoundedCornerShape(topStart = 20.dp, topEnd = 20.dp)
        val dragToClose = rememberSheetDrag(sheet, onDismiss)
        Column(
            modifier = Modifier
                .offset { IntOffset(0, sheet.drag.roundToInt()) }
                .fillMaxWidth()
                .heightIn(max = maxHeight)
                .nestedScroll(dragToClose)
                .clip(shape)
                .background(c.window)
                .border(1.dp, c.tint(c.line, c.accent, 0.4f), shape)   // klar abgesetzt, ohne Schleier dahinter
                .verticalScroll(sheet.scroll)
                .padding(start = HubDims.pad, end = HubDims.pad, top = 10.dp, bottom = HubDims.pad),
            verticalArrangement = Arrangement.spacedBy(HubDims.gap),
        ) {
            // Griff
            Box(
                Modifier
                    .align(Alignment.CenterHorizontally)
                    .size(40.dp, 4.dp)
                    .clip(RoundedCornerShape(2.dp))
                    .background(c.line)
            )
            content()
        }
    }
}

/**
 * Runterziehen zum Schließen (Nico): Steht der Inhalt ganz oben, schiebt der restliche Zug nach unten die Schublade
 * mit dem Finger mit; zurück nach oben schiebt sie erst wieder hoch, dann scrollt der Inhalt. Beim Loslassen: weit
 * genug unten (≥ 120 dp) oder schnell nach unten gewischt → zu, sonst federt sie zurück.
 */
@Composable
private fun rememberSheetDrag(sheet: HubSheetState, onDismiss: () -> Unit): NestedScrollConnection {
    val density = LocalDensity.current
    val dismiss by rememberUpdatedState(onDismiss)
    return remember(sheet, density) {
        val closeDistance = with(density) { 120.dp.toPx() }
        val closeSpeed = with(density) { 900.dp.toPx() }   // pro Sekunde
        object : NestedScrollConnection {
            override fun onPreScroll(available: Offset, source: NestedScrollSource): Offset {
                if (available.y < 0f && sheet.drag > 0f) {
                    val used = maxOf(available.y, -sheet.drag)
                    sheet.drag += used
                    return Offset(0f, used)
                }
                return Offset.Zero
            }

            override fun onPostScroll(consumed: Offset, available: Offset, source: NestedScrollSource): Offset {
                if (available.y > 0f && source == NestedScrollSource.UserInput) {
                    sheet.drag += available.y
                    return Offset(0f, available.y)
                }
                return Offset.Zero
            }

            override suspend fun onPreFling(available: Velocity): Velocity {
                if (sheet.drag <= 0f)
                    return Velocity.Zero
                if (sheet.drag >= closeDistance || available.y >= closeSpeed)
                    dismiss()   // fährt von der gezogenen Stelle aus nach unten raus
                else
                    animate(sheet.drag, 0f, animationSpec = tween(160)) { v, _ -> sheet.drag = v }
                return available
            }
        }
    }
}
