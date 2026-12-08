package me.magnum.melonds.pokehub.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.serialization.json.JsonObject

/**
 * PokéHub Emu, Duo (Phase 7d): Soul-Link-Paare wie im Hub-SaveViewer – „Zu klären“ (Partner tot, nur einer im Team,
 * im Team ohne Partner), Team, Box, Friedhof, Ohne Partner, Nicht im Run. Daten: [PokeHubController.duoLinks] =
 * core/hub_views views::duoLinks. Das eigene Pokémon steht immer links.
 */

/** Hinweis über den Teams: „N Sachen zu klären →“ (springt zu den Paaren) */
@Composable
fun TodoHint(count: Int, onClick: () -> Unit) {
    val shape = RoundedCornerShape(12.dp)
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(HubColors.tint(HubColors.window, HubColors.warning, 0.12f))
            .border(1.dp, HubColors.tint(HubColors.window, HubColors.warning, 0.55f), shape)
            .clickable(onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        Box(
            modifier = Modifier.size(22.dp).clip(CircleShape).background(HubColors.warning),
            contentAlignment = Alignment.Center,
        ) {
            Text(text = "!", fontSize = 14.sp, fontWeight = FontWeight.Black, color = HubColors.accentText)
        }
        Text(
            text = if (count == 1) "1 Sache zu klären" else "$count Sachen zu klären",
            fontSize = 14.sp,
            fontWeight = FontWeight.Bold,
            color = HubColors.text,
            modifier = Modifier.weight(1f),
        )
        Text(text = "Paare →", fontSize = 13.sp, color = HubColors.muted)
    }
}

@Composable
fun PairsView(links: JsonObject, partnerName: String) {
    val sections = links.arr("sections").objects()
    val ignored = links.arr("ignored").objects()
    Column(verticalArrangement = Arrangement.spacedBy(14.dp)) {
        if (sections.isEmpty()) {
            Text(
                text = "Noch keine Pokémon zum Verknüpfen.",
                fontSize = 13.sp,
                color = HubColors.muted,
                textAlign = TextAlign.Center,
                modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp),
            )
        } else {
            // Wer steht wo: links du, rechts der Partner (gleiche Spalten wie die Karten darunter)
            Row(modifier = Modifier.fillMaxWidth().padding(horizontal = 10.dp)) {
                Text(text = "Du", fontSize = 12.sp, fontWeight = FontWeight.Bold, color = HubColors.muted, modifier = Modifier.weight(1f))
                Box(Modifier.size(width = LINK_WIDTH, height = 1.dp))
                Text(text = partnerName, fontSize = 12.sp, fontWeight = FontWeight.Bold, color = HubColors.muted, modifier = Modifier.weight(1f))
            }
        }
        var todoShown = false
        sections.forEach { sec ->
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                if (sec.bool("todo") && !todoShown) {
                    todoShown = true
                    Text(
                        text = "ZU KLÄREN",
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Black,
                        letterSpacing = 1.2.sp,
                        color = HubColors.warning,
                        modifier = Modifier.padding(start = 4.dp),
                    )
                }
                SectionHead(sec)
                sec.arr("rows").objects().forEach { PairRow(it) }
            }
        }
        if (ignored.isNotEmpty())
            IgnoredList(ignored)
    }
}

@Composable
private fun SectionHead(sec: JsonObject) {
    Column(modifier = Modifier.padding(start = 4.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(text = sec.str("title"), fontSize = 15.sp, fontWeight = FontWeight.Bold, color = HubColors.text)
            CountBubble(sec.arr("rows")?.size ?: 0)
        }
        val hint = sec.str("hint")
        if (hint.isNotEmpty())
            Text(text = hint, fontSize = 12.sp, color = HubColors.muted)
    }
}

@Composable
private fun CountBubble(n: Int) {
    Box(
        modifier = Modifier
            .heightIn(min = 20.dp)
            .clip(RoundedCornerShape(10.dp))
            .background(HubColors.surface)
            .padding(horizontal = 7.dp, vertical = 1.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text = n.toString(), fontSize = 12.sp, fontWeight = FontWeight.Bold, color = HubColors.muted)
    }
}

/** Farbe nach Zustand der Zeile: ok · death · team · dead · solo */
private fun stateColor(state: String): Color = when (state) {
    "ok" -> HubColors.accent
    "death" -> FaintRed
    "team" -> HubColors.warning
    else -> HubColors.muted
}

private val LINK_WIDTH = 26.dp

/** Eine Zeile: Ort + Herkunft, darunter dein Pokémon – Kette – Pokémon des Partners, ggf. ein Hinweis */
@Composable
private fun PairRow(row: JsonObject) {
    val state = row.str("state")
    val color = stateColor(state)
    val problem = state == "death" || state == "team"
    val shape = RoundedCornerShape(14.dp)
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(HubColors.window)
            .border(1.dp, if (problem) HubColors.tint(HubColors.window, color, 0.6f) else HubColors.line, shape)
            .padding(start = 10.dp, end = 10.dp, top = 8.dp, bottom = 10.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(
                text = row.str("loc"),
                fontSize = 12.sp,
                fontWeight = FontWeight.Bold,
                color = HubColors.muted,
                modifier = Modifier.weight(1f),
            )
            SrcBadge(row.str("src"), row.str("srcText"))
        }
        val solo = row.str("type") == "solo"
        Row(verticalAlignment = Alignment.CenterVertically) {
            val me = row.obj("me")
            val partner = row.obj("partner")
            Box(Modifier.weight(1f)) { if (me != null) PairChip(me) else EmptySlot(row.str("note")) }
            LinkMark(color = if (solo) HubColors.muted else color, broken = solo)
            Box(Modifier.weight(1f)) { if (partner != null) PairChip(partner) else EmptySlot(row.str("note")) }
        }
        val note = row.str("note")
        if (!solo && note.isNotEmpty())
            Text(text = note, fontSize = 12.sp, color = if (problem) HubColors.tint(HubColors.text, color, 0.5f) else HubColors.muted)
    }
}

/** Herkunft des Paares: auto · prüfen · manuell · fest */
@Composable
private fun SrcBadge(src: String, text: String) {
    if (text.isEmpty())
        return
    val color = when (src) {
        "check" -> HubColors.warning
        "manual" -> HubColors.accent
        "locked" -> HubColors.highlight
        else -> HubColors.muted
    }
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(6.dp))
            .background(HubColors.tint(HubColors.window, color, 0.16f))
            .border(1.dp, HubColors.tint(HubColors.window, color, 0.5f), RoundedCornerShape(6.dp))
            .padding(horizontal = 6.dp, vertical = 1.dp),
    ) {
        Text(text = text, fontSize = 11.sp, fontWeight = FontWeight.Bold, color = HubColors.tint(HubColors.text, color, 0.6f))
    }
}

/** Pokémon in einer Zeile: Symbol, Name (✦ = Shiny), Level · wo es ist */
@Composable
fun PairChip(mon: JsonObject) {
    val dead = mon.bool("dead")
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
        MonIcon(mon, scale = 1, grey = dead)
        Column {
            Text(
                text = mon.str("nick") + if (mon.bool("shiny")) " ✦" else "",
                fontSize = 14.sp,
                fontWeight = FontWeight.Bold,
                color = if (dead) HubColors.muted else HubColors.text,
                lineHeight = 16.sp,
            )
            val where = mon.str("where")
            Text(
                text = if (mon.bool("egg")) where else "Lv ${mon.int("level")} · $where",
                fontSize = 11.sp,
                color = if (dead) HubColors.tint(HubColors.muted, DeadRed, 0.6f) else HubColors.muted,
                lineHeight = 13.sp,
            )
        }
    }
}

/** Leerer Platz, wo der Partner fehlt – mit dem Grund */
@Composable
private fun EmptySlot(reason: String) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .heightIn(min = 40.dp)
            .dashedBorder(HubColors.line, 10.dp)
            .padding(horizontal = 8.dp, vertical = 5.dp),
        verticalArrangement = Arrangement.Center,
    ) {
        Text(text = "Kein Partner", fontSize = 12.sp, fontWeight = FontWeight.Bold, color = HubColors.muted, lineHeight = 14.sp)
        if (reason.isNotEmpty())
            Text(text = reason, fontSize = 11.sp, color = HubColors.muted, lineHeight = 13.sp)
    }
}

/** Kettenglied zwischen den beiden: geschlossen = Paar, offen = kein Partner */
@Composable
private fun LinkMark(color: Color, broken: Boolean) {
    Canvas(modifier = Modifier.size(width = LINK_WIDTH, height = 14.dp)) {
        val stroke = Stroke(width = 2.dp.toPx())
        val w = (if (broken) 9 else 11).dp.toPx()   // offen schmaler, damit nichts an den leeren Platz stößt
        val h = 8.dp.toPx()
        val y = (size.height - h) / 2
        val gap = if (broken) 4.dp.toPx() else -3.dp.toPx()   // überlappend = verbunden
        val left = (size.width - (2 * w + gap)) / 2
        drawRoundRect(color, Offset(left, y), Size(w, h), CornerRadius(h / 2), style = stroke)
        drawRoundRect(color, Offset(left + w + gap, y), Size(w, h), CornerRadius(h / 2), style = stroke)
    }
}

/** „N nicht im Run“ – eingeklappt, wie Hub */
@Composable
private fun IgnoredList(ignored: List<JsonObject>) {
    var open by rememberSaveable { mutableStateOf(false) }
    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text(
            text = "${ignored.size} nicht im Run · " + if (open) "zuklappen" else "anzeigen",
            fontSize = 13.sp,
            color = HubColors.muted,
            modifier = Modifier
                .clip(RoundedCornerShape(8.dp))
                .clickable { open = !open }
                .padding(horizontal = 4.dp, vertical = 6.dp),
        )
        if (open) {
            Text(
                text = "Gehören nicht zum Run (z. B. VM-Helfer) und werden nicht verknüpft.",
                fontSize = 12.sp,
                color = HubColors.muted,
                modifier = Modifier.padding(start = 4.dp),
            )
            ignored.forEach { mon ->
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(12.dp))
                        .background(HubColors.window)
                        .border(1.dp, HubColors.line, RoundedCornerShape(12.dp))
                        .padding(horizontal = 10.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Box(Modifier.weight(1f)) { PairChip(mon) }
                    Text(text = if (mon.bool("mine")) "deins" else "Partner", fontSize = 12.sp, color = HubColors.muted)
                }
            }
        }
    }
}
