package me.magnum.melonds.pokehub.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.serialization.json.JsonObject

// PokéHub Emu: Verlauf des Runs (Vorlage HistoryPage.qml im Desktop-Fork), neueste oben. Gestaltung „Karten“ (Nico,
// 03.12.2026): jedes wichtige Ereignis als Karte mit großem Sprite und farbigem Streifen (Tod rötlich, Bild grau,
// Orden mit echtem Orden-Bild), Kleinkram (Level, Verschwunden, Start …) als schmale Zeile dazwischen.
// „Wichtig | Alles“: Alles zeigt auch Level-Ups. Daten: controller.runLog (views::runLog).

/** Wichtige Ereignisse → große Karte, alles andere → schmale Zeile */
private val MAJOR = setOf("catch", "starter", "gift", "egg", "hatch", "evolve", "death", "revive", "badge", "missed")

private fun typeColor(t: String): Color = when (t) {
    "catch", "starter" -> Color(0xFF50E880)
    "gift", "egg", "hatch" -> HubColors.accent
    "evolve" -> Color(0xFFA78BFA)
    "death" -> Color(0xFFE0566A)
    "missed" -> HubColors.warning   // verpasste Erstbegegnung (Phase 8)
    "revive" -> Color(0xFF40C8CC)
    "badge" -> Color(0xFFE8C547)
    else -> Color(0xFF8899CC)
}

private fun typeLabel(t: String): String = when (t) {
    "start" -> "Start"
    "catch" -> "Gefangen"
    "starter" -> "Starter"
    "gift" -> "Erhalten"
    "egg" -> "Ei"
    "hatch" -> "Geschlüpft"
    "evolve" -> "Entwickelt"
    "death" -> "Tot"
    "revive" -> "Zurückgenommen"
    "badge" -> "Orden"
    "level" -> "Level"
    "gone" -> "Verschwunden"
    "missed" -> "Verpasst"
    "rewind" -> "Savestate"
    else -> t
}

@Composable
fun HistoryPage(entry: HubEntry, controller: PokeHubController) {
    var filter by entry.state("filter") { mutableStateOf("important") }   // important = ohne Level-Ups, all = alles
    val listState = entry.state("list") { LazyListState() }
    val log = controller.runLog
    val shown = remember(log, filter) {
        log.objects().filter { filter == "all" || it.str("type") != "level" }.asReversed()
    }

    LazyColumn(
        state = listState,
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(HubDims.pad),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        item {
            Box(modifier = Modifier.fillMaxWidth().padding(bottom = 4.dp), contentAlignment = Alignment.Center) {
                Segmented(
                    options = listOf(SegOption("important", "Wichtig"), SegOption("all", "Alles")),
                    current = filter,
                    onPick = { filter = it },
                )
            }
        }
        items(shown) { e ->
            if (e.str("type") in MAJOR) BigCard(e) else SmallRow(e)
        }
        if (shown.isEmpty()) {
            item {
                Text(
                    text = if (controller.live.str("state") == "live")
                        "Noch nichts passiert. Fänge, Tode und Entwicklungen erscheinen hier automatisch."
                    else
                        "Starte dein Spiel und lade den Spielstand – dann erscheint hier, was in deinem Run passiert.",
                    fontSize = 14.sp,
                    color = HubColors.muted,
                    textAlign = TextAlign.Center,
                    modifier = Modifier.fillMaxWidth().padding(top = 40.dp),
                )
            }
        }
    }
}

/** Wichtiges Ereignis als Karte */
@Composable
private fun BigCard(e: JsonObject) {
    val type = e.str("type")
    val tone = typeColor(type)
    val dead = type == "death"
    val badge = type == "badge"
    val c = HubColors
    val shape = RoundedCornerShape(16.dp)
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .heightIn(min = 84.dp)
            .clip(shape)
            .background(if (dead) c.tint(c.window, tone, 0.16f) else c.window)
            .border(1.dp, if (dead) c.tint(c.window, tone, 0.55f) else c.line, shape)
            // farbiger Streifen links (4 dp, oben und unten 12 dp frei)
            .drawBehind {
                drawRoundRect(
                    color = tone,
                    topLeft = Offset(0f, 12.dp.toPx()),
                    size = Size(4.dp.toPx(), size.height - 24.dp.toPx()),
                    cornerRadius = CornerRadius(2.dp.toPx()),
                )
            }
            .padding(start = 16.dp, end = 12.dp, top = 10.dp, bottom = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        when {
            badge -> BadgeImage(e.str("badgeImage"), 64.dp)
            !e.containsKey("species") -> Spacer(Modifier.width(64.dp))
            e.int("species") == 0 -> PixelSprite(url = iconUrl("egg"), box = 64.dp)
            else -> PixelSprite(url = spriteUrl(e.int("species").toString()), box = 64.dp, filter = if (dead) GreyFaint else null)
        }
        Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(
                    text = (if (dead) "☠ " else "") + typeLabel(type).uppercase(),
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Black,
                    letterSpacing = 1.sp,
                    color = tone,
                    modifier = Modifier.weight(1f),
                )
                Text(text = e.str("time"), fontSize = 11.sp, fontFamily = FontFamily.Monospace, color = c.muted)
            }
            Text(text = e.str("name"), fontSize = 17.sp, fontWeight = FontWeight.Bold, color = c.text)
            if (e.str("sub").isNotEmpty())
                Text(text = e.str("sub"), fontSize = 12.sp, color = c.muted)
            // Erklärung (falsch entwickelt: woraus, wozu, wer die Sperre auslöst)
            if (e.str("detail").isNotEmpty())
                Text(text = e.str("detail"), fontSize = 12.sp, color = c.text)
        }
    }
}

/** Kleinkram als schmale Zeile */
@Composable
private fun SmallRow(e: JsonObject) {
    val type = e.str("type")
    Row(
        modifier = Modifier.fillMaxWidth().padding(horizontal = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Box(Modifier.size(6.dp).clip(CircleShape).background(typeColor(type)))
        Text(
            text = typeLabel(type) + ": " + e.str("name") + (if (e.str("sub").isNotEmpty()) " · " + e.str("sub") else ""),
            fontSize = 12.sp,
            color = HubColors.muted,
            modifier = Modifier.weight(1f),
        )
        Text(text = e.str("time"), fontSize = 11.sp, fontFamily = FontFamily.Monospace, color = HubColors.muted)
    }
}
