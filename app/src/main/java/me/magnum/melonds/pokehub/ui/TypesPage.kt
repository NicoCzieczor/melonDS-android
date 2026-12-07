package me.magnum.melonds.pokehub.ui

import android.os.SystemClock
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGesturesAfterLongPress
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.boundsInRoot
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInRoot
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.doubleOrNull
import kotlinx.serialization.json.intOrNull
import kotlinx.serialization.json.put
import kotlin.math.roundToInt

/**
 * PokéHub Emu: Typen-Seite (Vorlage: TypesPage.qml im Desktop-Fork, dort aus Hub Typrechner/). Gen 4 = Platin:
 * kein Fee-Typ. Drei Felder: Angriff → Verteidiger, 2. Typ; angetippte Typen füllen das aktive Feld.
 * Gerechnet wird im Kern (views::call), hier wird nur angezeigt.
 */
class TypesState {
    var atk by mutableIntStateOf(-1)
    var def1 by mutableIntStateOf(-1)
    var def2 by mutableIntStateOf(-1)
    var active by mutableStateOf("def1")   // Feld, das der nächste angetippte Typ füllt: "atk", "def1", "def2"

    val hasAtk get() = atk >= 0
    val hasDef get() = def1 >= 0

    fun pick(t: Int) {
        if (active == "atk") {
            atk = if (atk == t) -1 else t
            if (atk >= 0 && def1 < 0)
                active = "def1"
            return
        }
        // Verteidiger: schon gewählten Typ antippen = wieder abwählen (2. Typ rückt nach)
        if (t == def1) { def1 = def2; def2 = -1; active = "def1"; return }
        if (t == def2) { def2 = -1; return }
        if (active == "def1" || def1 < 0) {
            def1 = t
            if (def2 < 0)
                active = "def2"
        } else {
            def2 = t
        }
    }

    fun clearSlot(role: String) {
        when (role) {
            "atk" -> atk = -1
            "def1" -> { def1 = def2; def2 = -1 }
            else -> def2 = -1
        }
        active = if (role == "def2" && def1 < 0) "def1" else role
    }

    fun clearAll() {
        atk = -1; def1 = -1; def2 = -1; active = "def1"
    }

    /** Typ [t] per Ziehen in Feld [role] gelegt. Aktives Feld rückt danach weiter wie beim Antippen. */
    fun dropInto(role: String, t: Int) {
        when (role) {
            "atk" -> {
                atk = t
                if (def1 < 0)
                    active = "def1"
            }
            "def1" -> {
                if (def2 == t)
                    def2 = -1   // derselbe Typ nicht zweimal
                def1 = t
                active = if (def2 < 0) "def2" else "def1"
            }
            else -> when {
                def1 < 0 -> { def1 = t; active = "def2" }   // 2. Typ ohne ersten: rückt nach vorn
                def1 != t -> { def2 = t; active = "def2" }
            }
        }
    }
}

/** Ein Typ, der gerade gezogen wird: Finger-Position (Root-Koordinaten), wo die Plakette gegriffen wurde, Größe */
private class TypeDrag(val typeId: Int, val grab: Offset, val chipSize: IntSize, finger: Offset) {
    var finger by mutableStateOf(finger)
}

private fun roleName(r: String) = when (r) {
    "atk" -> "Angriff"
    "def1" -> "Verteidiger"
    else -> "2. Typ"
}

private fun matchupText(m: Double) = when {
    m >= 4 -> "Extrem effektiv"
    m >= 2 -> "Sehr effektiv"
    m >= 1 -> "Neutral"
    m >= 0.5 -> "Nicht sehr effektiv"
    m > 0 -> "Kaum wirksam"
    else -> "Keine Wirkung"
}

/** Zahlenliste aus dem Kern-JSON ([1, 8, 9]) */
fun JsonObject?.ints(key: String): List<Int> =
    (this?.get(key) as? JsonArray)?.mapNotNull { (it as? JsonPrimitive)?.intOrNull } ?: emptyList()

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun TypesPage(entry: HubEntry) {
    val s = entry.state("types") { TypesState() }
    val types = LocalHubTypes.current
    val info = LocalHubInfo.current

    val defense by rememberView("defenseProfile", buildJsonObject { put("def1", s.def1); put("def2", s.def2) })
    val offense by rememberView("offenseProfile", buildJsonObject { put("atk", s.atk) })
    val matchupJson by rememberView("effectiveness", buildJsonObject { put("atk", s.atk); put("def1", s.def1); put("def2", s.def2) })
    val examplesJson by rememberView("speciesWithTypes", buildJsonObject { put("t1", s.def1); put("t2", s.def2) })

    val matchup = if (s.hasAtk && s.hasDef) (matchupJson as? JsonPrimitive)?.doubleOrNull ?: -1.0 else -1.0
    val examples = if (s.hasDef) (examplesJson as? JsonArray)?.mapNotNull { (it as? JsonObject).str("name").ifEmpty { null } } ?: emptyList() else emptyList()
    val defName = types.nameOf(s.def1) + if (s.def2 >= 0) " / " + types.nameOf(s.def2) else ""

    // Ziehen: Typ gedrückt halten und in ein Feld ziehen (Nico). Kurz antippen bleibt wie bisher.
    var drag by remember { mutableStateOf<TypeDrag?>(null) }
    var lastDragEnd by remember { mutableLongStateOf(0L) }
    val slotBounds = remember { mutableStateMapOf<String, Rect>() }
    var pageOrigin by remember { mutableStateOf(Offset.Zero) }
    val haptic = LocalHapticFeedback.current
    val dropRole = drag?.let { d -> slotBounds.entries.firstOrNull { it.value.contains(d.finger) }?.key }

    fun endDrag(drop: Boolean) {
        val d = drag ?: return
        if (drop)
            slotBounds.entries.firstOrNull { it.value.contains(d.finger) }?.key?.let { s.dropInto(it, d.typeId) }
        drag = null
        lastDragEnd = SystemClock.uptimeMillis()
    }

    Box(modifier = Modifier.onGloballyPositioned { pageOrigin = it.positionInRoot() }) {
        Column(
            modifier = Modifier
                .verticalScroll(entry.scroll)
                .padding(HubDims.pad),
            verticalArrangement = Arrangement.spacedBy(HubDims.gap),
        ) {
            // ── Auswahl ──
            HubCard {
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                    Slot(s, "atk", s.atk, "Typ wählen", dropRole == "atk") { slotBounds["atk"] = it }
                    Text(text = "→", fontSize = 18.sp, color = HubColors.accent, modifier = Modifier.alpha(0.7f))
                    Slot(s, "def1", s.def1, "Typ wählen", dropRole == "def1") { slotBounds["def1"] = it }
                    Slot(s, "def2", s.def2, "optional", dropRole == "def2") { slotBounds["def2"] = it }
                }

                Row(modifier = Modifier.fillMaxWidth().padding(top = 2.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        text = buildAnnotatedString {
                            append("Typ für ")
                            withStyle(SpanStyle(color = HubColors.accent, fontWeight = FontWeight.Bold)) { append(roleName(s.active)) }
                            append(" antippen")
                        },
                        fontSize = 13.sp,
                        color = HubColors.muted,
                        modifier = Modifier.weight(1f),
                    )
                    if (s.hasAtk || s.hasDef) {
                        Text(
                            text = "Leeren",
                            fontSize = 13.sp,
                            color = HubColors.muted,
                            modifier = Modifier
                                .clip(RoundedCornerShape(8.dp))
                                .clickable { s.clearAll() }
                                .padding(horizontal = 8.dp, vertical = 4.dp),
                        )
                    }
                }

                // Alle Typen, drei je Zeile
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    types.chunked(3).forEach { row ->
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            row.forEach { t ->
                                DraggableTypeChip(
                                    type = t,
                                    selected = t.id == s.atk || t.id == s.def1 || t.id == s.def2,
                                    onTap = {
                                        // Loslassen nach dem Ziehen zählt nicht als Antippen
                                        if (drag == null && SystemClock.uptimeMillis() - lastDragEnd > 300)
                                            s.pick(t.id)
                                    },
                                    onDragStart = { d ->
                                        haptic.performHapticFeedback(HapticFeedbackType.LongPress)
                                        drag = d
                                    },
                                    onDragMove = { delta -> drag?.let { it.finger += delta } },
                                    onDragEnd = { endDrag(drop = true) },
                                    onDragCancel = { endDrag(drop = false) },
                                )
                            }
                            repeat(3 - row.size) { Spacer(Modifier.weight(1f)) }
                        }
                    }
                }
            }

            // ── Ergebnis: Angriff gegen Verteidiger ──
            if (matchup >= 0) {
                HubCard {
                    Row(horizontalArrangement = Arrangement.spacedBy(16.dp), verticalAlignment = Alignment.CenterVertically) {
                        Text(text = multText(matchup), fontSize = 36.sp, fontWeight = FontWeight.Black, color = multColor(matchup))
                        Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                            Text(text = matchupText(matchup), fontSize = 18.sp, fontWeight = FontWeight.Bold, color = HubColors.text)
                            Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
                                TypeIcon(s.atk, 20.dp)
                                Text(text = types.nameOf(s.atk), fontSize = 13.sp, color = HubColors.muted)
                                Text(text = "gegen", fontSize = 13.sp, color = HubColors.muted, modifier = Modifier.alpha(0.7f))
                                TypeIcon(s.def1, 20.dp)
                                if (s.def2 >= 0)
                                    TypeIcon(s.def2, 20.dp)
                                Text(text = defName, fontSize = 13.sp, color = HubColors.muted, maxLines = 1,
                                    overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f))
                            }
                        }
                    }
                }
            }

            // ── Verteidiger ──
            if (s.hasDef) {
                val d = defense as? JsonObject
                HubCard(heading = "$defName verteidigt", sub = "Gegen Attacken jedes Typs") {
                    EffectRow(4.0, "Doppelt schwach", d.ints("x4"))
                    EffectRow(2.0, "Schwach", d.ints("x2"))
                    EffectRow(0.5, "Resistent", d.ints("x05"))
                    EffectRow(0.25, "Doppelt resistent", d.ints("x025"))
                    EffectRow(0.0, "Immun", d.ints("x0"))
                }
            }

            // ── Angreifer ──
            if (s.hasAtk) {
                val o = offense as? JsonObject
                HubCard(heading = types.nameOf(s.atk) + "-Attacken", sub = "Gegen einzelne Typen") {
                    EffectRow(2.0, "Sehr effektiv", o.ints("x2"))
                    EffectRow(0.5, "Nicht sehr effektiv", o.ints("x05"))
                    EffectRow(0.0, "Keine Wirkung", o.ints("x0"))
                }
            }

            // ── Pokémon mit dieser Kombination ──
            if (s.hasDef && examples.isNotEmpty()) {
                HubCard(heading = "Pokémon mit $defName", sub = "${examples.size} in ${info.gameName} (${info.dataLabel})") {
                    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        examples.forEach { NamePill(it) }
                    }
                }
            }

            // Noch nichts gewählt
            if (!s.hasAtk && !s.hasDef) {
                Text(
                    text = "Wähle oben einen Angriffstyp, einen Verteidiger – oder beides.",
                    fontSize = 14.sp,
                    color = HubColors.muted,
                    textAlign = TextAlign.Center,
                    modifier = Modifier
                        .fillMaxWidth()
                        .dashedBorder(HubColors.line, HubDims.radius)
                        .padding(horizontal = 20.dp, vertical = 28.dp),
                )
            }
        }

        // Gezogene Plakette hängt am Finger (etwas größer, mit weißem Ring)
        drag?.let { d ->
            val density = LocalDensity.current
            TypeChip(
                typeId = d.typeId,
                text = types.nameOf(d.typeId),
                selected = true,
                modifier = Modifier
                    .offset {
                        IntOffset(
                            (d.finger.x - d.grab.x - pageOrigin.x).roundToInt(),
                            (d.finger.y - d.grab.y - pageOrigin.y).roundToInt(),
                        )
                    }
                    .size(with(density) { d.chipSize.width.toDp() }, with(density) { d.chipSize.height.toDp() })
                    .graphicsLayer { scaleX = 1.08f; scaleY = 1.08f },
            )
        }
    }
}

/** Typ-Plakette im Raster: antippen = auswählen, gedrückt halten und ziehen = in ein Feld legen */
@Composable
private fun RowScope.DraggableTypeChip(
    type: HubType,
    selected: Boolean,
    onTap: () -> Unit,
    onDragStart: (TypeDrag) -> Unit,
    onDragMove: (Offset) -> Unit,
    onDragEnd: () -> Unit,
    onDragCancel: () -> Unit,
) {
    var bounds by remember { mutableStateOf(Rect.Zero) }
    val start by rememberUpdatedState(onDragStart)
    val move by rememberUpdatedState(onDragMove)
    val end by rememberUpdatedState(onDragEnd)
    val cancel by rememberUpdatedState(onDragCancel)
    TypeChip(
        typeId = type.id,
        text = type.de,
        selected = selected,
        onClick = onTap,
        modifier = Modifier
            .weight(1f)
            .onGloballyPositioned { bounds = it.boundsInRoot() }
            .pointerInput(type.id) {
                detectDragGesturesAfterLongPress(
                    onDragStart = { grab ->
                        start(TypeDrag(type.id, grab, IntSize(bounds.width.roundToInt(), bounds.height.roundToInt()), bounds.topLeft + grab))
                    },
                    onDrag = { change, delta ->
                        change.consume()
                        move(delta)
                    },
                    onDragEnd = { end() },
                    onDragCancel = { cancel() },
                )
            },
    )
}

/** Auswahlfeld (Angriff / Verteidiger / 2. Typ) wie im Hub (.slot): leer gestrichelt, gefüllt in der Typfarbe */
@Composable
private fun RowScope.Slot(
    s: TypesState,
    role: String,
    typeId: Int,
    placeholder: String,
    dropTarget: Boolean,
    onBounds: (Rect) -> Unit,
) {
    val types = LocalHubTypes.current
    val isActive = s.active == role
    val filled = typeId >= 0
    val tc = HubTypeColors.of(typeId)
    val shape = RoundedCornerShape(16.dp)

    val frame = when {
        // Beim Ziehen über dem Feld: hervorgehoben (heller, Rand in Akzentfarbe)
        dropTarget && filled -> Modifier.clip(shape).background(tc.lighter(1.12f)).border(3.dp, HubColors.accent, shape)
        dropTarget -> Modifier.clip(shape).background(HubColors.surfaceHover).border(3.dp, HubColors.accent, shape)
        filled -> Modifier.clip(shape).background(tc).let { if (isActive) it.border(3.dp, Color.White, shape) else it }
        isActive -> Modifier.clip(shape).background(HubColors.surface).border(2.dp, HubColors.accent, shape)
        else -> Modifier.clip(shape).background(HubColors.surface).dashedBorder(Color(0xFF4A4E85), 16.dp)
    }

    Box(
        modifier = Modifier
            .weight(1f)
            .height(100.dp)
            .onGloballyPositioned { onBounds(it.boundsInRoot()) }
            .graphicsLayer { if (dropTarget) { scaleX = 1.04f; scaleY = 1.04f } }
            .then(frame)
            .clickable { s.active = role },
    ) {
        Text(
            text = roleName(role).uppercase(),
            fontSize = 10.sp,
            fontWeight = FontWeight.Bold,
            letterSpacing = 0.8.sp,
            color = if (filled) onColor(tc) else if (isActive) HubColors.accent else HubColors.muted,
            maxLines = 1,
            modifier = Modifier
                .align(Alignment.TopCenter)
                .padding(top = 8.dp)
                .alpha(if (filled) 0.8f else 1f),
        )
        Column(
            modifier = Modifier.align(Alignment.Center).offset(y = 8.dp).padding(horizontal = 6.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(5.dp),
        ) {
            if (filled) {
                TypeIcon(typeId, 32.dp)
                Text(
                    text = types.nameOf(typeId),
                    fontSize = 14.sp,
                    fontWeight = FontWeight.Bold,
                    color = onColor(tc),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            } else {
                Box(
                    modifier = Modifier
                        .size(28.dp)
                        .clip(CircleShape)
                        .background(HubColors.surfaceHover)
                        .border(1.dp, HubColors.line, CircleShape),
                    contentAlignment = Alignment.Center,
                ) {
                    Text(text = "+", fontSize = 17.sp, color = if (isActive) HubColors.accent else HubColors.muted)
                }
                Text(text = placeholder, fontSize = 12.sp, color = HubColors.muted, maxLines = 1)
            }
        }
        // ✕ unten rechts: Feld leeren (oben ist zu wenig Platz neben „VERTEIDIGER“)
        if (filled) {
            Box(
                modifier = Modifier
                    .align(Alignment.BottomEnd)
                    .padding(5.dp)
                    .size(22.dp)
                    .clip(CircleShape)
                    .background(tc.darker(1.4f))
                    .clickable { s.clearSlot(role) },
                contentAlignment = Alignment.Center,
            ) {
                Text(text = "✕", fontSize = 10.sp, color = HubColors.text)
            }
        }
    }
}
