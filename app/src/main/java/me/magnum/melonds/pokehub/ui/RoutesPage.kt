package me.magnum.melonds.pokehub.ui

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.jsonObject
import me.magnum.melonds.pokehub.PokeHubNative

// PokéHub Emu (Phase 8): Erstbegegnung je Ort und gesperrte Arten (Regeln von Nico und Freund, CLAUDE.md 10.1).
// Alles kommt fertig aus dem Kern (views::routes), hier nur Darstellung. Die App zeigt an, sie erzwingt nichts.

private val CaughtGreen = Color(0xFF4CD07D)
private val MissedRed = Color(0xFFE0566A)

/** Farbe zum Urteil über den laufenden Wildkampf (views::routes battle.kind) */
private fun verdictColor(kind: String): Color = when (kind) {
    "counts" -> CaughtGreen
    "blocked" -> HubColors.warning
    else -> HubColors.muted
}

@Composable
fun RoutesPage(entry: HubEntry, controller: PokeHubController) {
    var showAll by entry.state("showAll") { mutableStateOf(false) }   // false = kurze Liste (davor, hier, nächste 3)
    val listState = entry.state("list") { LazyListState() }
    val expanded = entry.state("expanded") { mutableStateMapOf<String, Boolean>() }
    var showBlocked by entry.state("blocked") { mutableStateOf(false) }
    var blockedPick by entry.state("blockedPick") { mutableStateOf(-1) }
    val page = controller.routes
    val rows = page.arr("rows").objects()
    val here = page.int("here")
    val near = page.arr("near")?.mapNotNull { (it as? kotlinx.serialization.json.JsonPrimitive)?.content?.toIntOrNull() } ?: emptyList()
    val marker = page.obj("hereMarker")   // man steht in einer Stadt ohne wilde Pokémon
    // Einträge: Orte (kurz: near, sonst alle) und die Markierung „du bist hier“ (JsonObject mit "marker")
    val shown = remember(rows, near, showAll, marker) {
        val idx = if (showAll) rows.indices.toList() else near
        val after = marker?.int("after") ?: -2
        buildList {
            if (marker != null && after < 0) add(markerEntry(marker))
            for (i in idx) {
                rows.getOrNull(i)?.let { add(it) }
                if (marker != null && after == i) add(markerEntry(marker))
            }
        }
    }
    val c = HubColors

    // Spiel ohne Ortsliste (S2/W2): Erstbegegnungen gibt es dort noch nicht – ehrlich sagen statt leerer Bilanz
    if (page != null && rows.isEmpty()) {
        Box(modifier = Modifier.fillMaxSize().padding(horizontal = HubDims.pad * 2), contentAlignment = Alignment.Center) {
            Text(
                text = "Für " + LocalHubInfo.current.gameName.ifEmpty { "dieses Spiel" } +
                    " gibt es die Begegnungen noch nicht. Fänge, Tode und Run laufen trotzdem mit.",
                fontSize = 14.sp,
                color = c.muted,
                textAlign = TextAlign.Center,
            )
        }
        return
    }

    LazyColumn(
        state = listState,
        modifier = Modifier.fillMaxSize(),
        contentPadding = PaddingValues(HubDims.pad),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        item {
            // Kopf: Bilanz, aktueller Ort, laufender Kampf
            val counts = page.obj("counts")
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(HubDims.radius))
                    .background(c.window)
                    .border(1.dp, c.line, RoundedCornerShape(HubDims.radius))
                    .padding(14.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                Row(horizontalArrangement = Arrangement.SpaceEvenly, modifier = Modifier.fillMaxWidth()) {
                    Stat(counts.int("caught"), "gefangen", CaughtGreen)
                    Stat(counts.int("missed"), "verpasst", MissedRed)
                    Stat(counts.int("open"), "offen", c.muted)
                }
                if ((here >= 0 && here < rows.size) || marker != null)
                    Text(
                        text = if (here >= 0 && here < rows.size) "Du bist hier: " + rows[here].str("name") + " – " + stateText(rows[here])
                               else "Du bist hier: " + marker.str("name"),
                        fontSize = 13.sp,
                        color = c.text,
                        textAlign = TextAlign.Center,
                        modifier = Modifier.fillMaxWidth(),
                    )
                val battle = page.obj("battle")
                if (battle != null)
                    VerdictPill(battle, Modifier.align(Alignment.CenterHorizontally))
                if (!page.bool("hasRun"))
                    Text(
                        text = "Starte dein Spiel und lade den Spielstand – dann zählt die App jede Erstbegegnung mit.",
                        fontSize = 13.sp,
                        color = c.muted,
                        textAlign = TextAlign.Center,
                        modifier = Modifier.fillMaxWidth(),
                    )
            }
        }
        val starter = page.obj("starter")
        if (starter != null && showAll) {
            item { StarterRow(starter) }
        }
        items(shown, key = { (if (it.bool("marker")) "§" else "") + it.str("name") }) { row ->
            if (row.bool("marker")) {
                HereMarker(row.str("name"))
                return@items
            }
            val name = row.str("name")
            RouteRow(
                row = row,
                here = row.bool("here"),
                expanded = expanded[name] == true,
                onToggle = { expanded[name] = expanded[name] != true },
            )
        }
        // Ausklappen: alle Orte (Nico 10.12.: nicht ewig scrollen müssen)
        if (rows.size > near.size) {
            item {
                Text(
                    text = if (showAll) "▴ Nur die nächsten Orte" else "▾ Alle " + rows.size + " Orte anzeigen",
                    fontSize = 14.sp,
                    fontWeight = FontWeight.Bold,
                    color = c.accent,
                    textAlign = TextAlign.Center,
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(8.dp))
                        .clickable { showAll = !showAll }
                        .padding(vertical = 10.dp),
                )
            }
        }
        // Gesperrte Arten: eingeklappt, Symbol antippen zeigt den Grund
        val blocked = page.arr("blocked").objects()
        if (blocked.isNotEmpty()) {
            item {
                Text(
                    text = (if (showBlocked) "▾ " else "▸ ") + "Gesperrte Arten",
                    fontSize = 14.sp,
                    fontWeight = FontWeight.Bold,
                    color = c.accent,
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(8.dp))
                        .clickable { showBlocked = !showBlocked }
                        .padding(vertical = 10.dp, horizontal = 4.dp),
                )
            }
            if (showBlocked) {
                item { BlockedGrid(blocked, page.obj("blockedCounts"), blockedPick) { blockedPick = if (blockedPick == it) -1 else it } }
            }
        }
    }
}

private fun markerEntry(marker: JsonObject): JsonObject = JsonObject(
    mapOf(
        "marker" to kotlinx.serialization.json.JsonPrimitive(true),
        "name" to kotlinx.serialization.json.JsonPrimitive(marker.str("name")),
    )
)

/** „Du bist hier“ zwischen zwei Orten, wenn man in einer Stadt ohne wilde Pokémon steht */
@Composable
private fun HereMarker(name: String) {
    val c = HubColors
    Box(modifier = Modifier.fillMaxWidth().heightIn(min = 28.dp), contentAlignment = Alignment.Center) {
        Box(Modifier.fillMaxWidth().heightIn(min = 2.dp, max = 2.dp).background(c.accent))
        Text(
            text = "● Du bist hier: $name",
            fontSize = 12.sp,
            fontWeight = FontWeight.Bold,
            color = c.accent,
            modifier = Modifier
                .clip(RoundedCornerShape(12.dp))
                .background(c.bg)
                .border(1.dp, c.accent, RoundedCornerShape(12.dp))
                .padding(horizontal = 10.dp, vertical = 3.dp),
        )
    }
}

@Composable
private fun Stat(value: Int, label: String, color: Color) {
    Column(horizontalAlignment = Alignment.CenterHorizontally) {
        Text(text = value.toString(), fontSize = 22.sp, fontWeight = FontWeight.Black, color = color)
        Text(text = label, fontSize = 11.sp, color = HubColors.muted)
    }
}

private fun stateText(row: JsonObject): String = when (row.str("state")) {
    "caught" -> if (row.bool("before")) "vor der App gefangen" else "gefangen"
    "missed" -> row.str("result").ifEmpty { "verpasst" }
    else -> "noch keine Begegnung"
}

/** Urteil über den laufenden Wildkampf (auf der Seite und als Schild über dem Spiel) */
@Composable
private fun VerdictPill(battle: JsonObject, modifier: Modifier = Modifier) {
    val color = verdictColor(battle.str("kind"))
    val shape = RoundedCornerShape(14.dp)
    Text(
        text = battle.str("text"),
        fontSize = 12.sp,
        fontWeight = FontWeight.Bold,
        color = HubColors.text,
        modifier = modifier
            .clip(shape)
            .background(HubColors.tint(HubColors.window, color, 0.22f))
            .border(1.dp, HubColors.tint(HubColors.window, color, 0.7f), shape)
            .padding(horizontal = 12.dp, vertical = 6.dp),
    )
}

@Composable
private fun StarterRow(mon: JsonObject) {
    val shape = RoundedCornerShape(12.dp)
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(HubColors.window)
            .border(1.dp, HubColors.line, shape)
            .padding(horizontal = 12.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Text(text = "Starter", fontSize = 15.sp, fontWeight = FontWeight.Bold, color = HubColors.text)
            Text(text = "gewählt", fontSize = 12.sp, color = HubColors.muted)
        }
        MonChip(mon)
    }
}

@Composable
private fun RouteRow(row: JsonObject, here: Boolean, expanded: Boolean, onToggle: () -> Unit) {
    val c = HubColors
    val state = row.str("state")
    val tone = when (state) {
        "caught" -> CaughtGreen
        "missed" -> MissedRed
        else -> c.muted
    }
    val shape = RoundedCornerShape(12.dp)
    val skipped = row.arr("skipped").objects()
    val later = row.int("later")
    val more = skipped.isNotEmpty() || later > 0
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(if (state == "missed") c.tint(c.window, MissedRed, 0.10f) else c.window)
            .border(if (here) 2.dp else 1.dp, if (here) c.accent else c.line, shape)
            .clickable(enabled = more, onClick = onToggle)
            .padding(horizontal = 12.dp, vertical = 6.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.heightIn(min = 44.dp)) {
            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(1.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        text = row.str("name"),
                        fontSize = 15.sp,
                        fontWeight = FontWeight.Bold,
                        color = if (state == "open") c.muted else c.text,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    if (here)
                        Text(text = "  DU BIST HIER", fontSize = 10.sp, fontWeight = FontWeight.Black, color = c.accent)
                }
                val sub = buildList {
                    add(stateText(row))
                    if (row.str("time").isNotEmpty()) add(row.str("time"))
                    if (skipped.isNotEmpty()) add(skipped.size.toString() + " übersprungen")
                } .joinToString(" · ")
                Text(text = sub, fontSize = 12.sp, color = if (state == "open") c.muted else tone)
            }
            val mon = row.obj("mon")
            if (mon != null)
                MonChip(mon, grey = state == "missed" || mon.str("fate") == "dead" || mon.str("fate") == "gone")
        }
        if (expanded) {
            skipped.forEach { s ->
                Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(top = 2.dp)) {
                    PixelSprite(url = iconUrl(s.str("sprite")), width = 40.dp, height = 30.dp, fallbackUrl = iconUrl(s.int("species").toString()))
                    Text(
                        text = s.str("name") + " – zählt nicht: " + s.str("why"),
                        fontSize = 12.sp,
                        color = c.muted,
                        modifier = Modifier.padding(start = 6.dp),
                    )
                }
            }
            if (later > 0)
                Text(
                    text = "Danach noch $later Wildkampf" + (if (later == 1) "" else "e") + " (zählen nicht mehr)",
                    fontSize = 12.sp,
                    color = c.muted,
                    modifier = Modifier.padding(top = 4.dp, bottom = 2.dp),
                )
        }
    }
}

/** Pokémon rechts in der Zeile: Symbol, Name, Level; tot ☠ */
@Composable
private fun MonChip(mon: JsonObject, grey: Boolean = false) {
    val fate = mon.str("fate")
    Row(verticalAlignment = Alignment.CenterVertically) {
        Column(horizontalAlignment = Alignment.End, modifier = Modifier.widthIn(max = 140.dp)) {
            Text(
                text = (if (fate == "dead") "☠ " else "") + mon.str("nick") + (if (mon.bool("shiny")) " ✦" else ""),
                fontSize = 13.sp,
                fontWeight = FontWeight.Bold,
                color = if (fate == "dead") MissedRed else HubColors.text,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            Text(
                text = "Lv " + mon.int("level") + (if (fate == "gone") " · weg" else ""),
                fontSize = 11.sp,
                color = HubColors.muted,
            )
        }
        MonIcon(mon, scale = 1, grey = grey)
    }
}

/** Farbe einer Sperre nach Grund (Nico 10.12.): verpasst, tot, Glücksrad, Dupe */
private fun blockColor(kind: String): Color = when (kind) {
    "missed" -> HubColors.warning
    "dead" -> MissedRed
    "wheel" -> Color(0xFFA78BFA)
    else -> Color(0xFF8899CC)
}

private val BLOCK_KINDS = listOf("missed" to "Verpasst", "dead" to "Tot", "wheel" to "Glücksrad", "dupe" to "Dupe")

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun BlockedGrid(blocked: List<JsonObject>, counts: JsonObject?, picked: Int, onPick: (Int) -> Unit) {
    val c = HubColors
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .background(c.window)
            .border(1.dp, c.line, RoundedCornerShape(12.dp))
            .padding(8.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        // Legende mit Anzahl
        FlowRow(horizontalArrangement = Arrangement.spacedBy(12.dp), modifier = Modifier.padding(horizontal = 4.dp)) {
            BLOCK_KINDS.filter { counts.int(it.first) > 0 }.forEach { (kind, label) ->
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(10.dp).clip(androidx.compose.foundation.shape.CircleShape).background(blockColor(kind)))
                    Text(text = " $label " + counts.int(kind), fontSize = 12.sp, color = c.text)
                }
            }
        }
        val pick = blocked.firstOrNull { it.int("species") == picked }
        Text(
            text = if (pick != null) {
                val covers = pick.arr("covers")?.mapNotNull { (it as? kotlinx.serialization.json.JsonPrimitive)?.content } ?: emptyList()
                pick.str("name") + ": " + pick.str("why") + (if (covers.isNotEmpty()) " · sperrt auch " + covers.joinToString(", ") else "")
            } else "Je Sperre ein Pokémon – antippen zeigt Grund und was sie mitsperrt.",
            fontSize = 12.sp,
            color = if (pick != null) c.text else c.muted,
            modifier = Modifier.padding(horizontal = 4.dp),
        )
        FlowRow(horizontalArrangement = Arrangement.spacedBy(2.dp), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            blocked.forEach { b ->
                val species = b.int("species")
                val tone = blockColor(b.str("kind"))
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(8.dp))
                        .background(c.tint(c.window, tone, if (species == picked) 0.45f else 0.2f))
                        .border(1.dp, c.tint(c.window, tone, 0.6f), RoundedCornerShape(8.dp))
                        .clickable { onPick(species) }
                        .padding(2.dp),
                ) {
                    PixelSprite(url = iconUrl(b.str("sprite")), width = 40.dp, height = 30.dp, filter = GreyMissing)
                }
            }
        }
    }
}

/**
 * Dezentes Schild über dem Spiel (Nico 07.12.2026: „subtiler“): nur bei einer Erstbegegnung, die zählt, oder bei einer
 * gesperrten Art (nächste zählt) – ein paar Sekunden oben in der Mitte, dann weg. Fragt dafür auch bei geschlossenem
 * PokéHub alle 400 ms die Kampf-Revision ab (billig) und holt nur bei Kampfbeginn die Begegnungs-Seite.
 */
@Composable
fun EncounterBadge(controller: PokeHubController) {
    var verdict by remember { mutableStateOf<JsonObject?>(null) }
    var lastShown by remember { mutableStateOf<JsonObject?>(null) }   // bleibt beim Ausblenden stehen
    LaunchedEffect(Unit) {
        var seen = PokeHubNative.battleRevision()   // ein schon laufender Kampf beim Start zählt nicht neu
        while (isActive) {
            val revision = PokeHubNative.battleRevision()
            if (revision != seen) {
                seen = revision
                val battle = withContext(Dispatchers.Default) {
                    runCatching { Json.parseToJsonElement(PokeHubNative.routesJson()).jsonObject }.getOrNull()
                }.obj("battle")
                verdict = battle?.takeIf { it.str("kind") == "counts" || it.str("kind") == "blocked" }
                if (verdict != null)
                    lastShown = verdict
            }
            delay(400)
        }
    }
    LaunchedEffect(verdict) {
        if (verdict != null) {
            delay(5000)
            verdict = null
        }
    }
    Box(modifier = Modifier.fillMaxSize().windowInsetsPadding(WindowInsets.safeDrawing), contentAlignment = Alignment.TopCenter) {
        AnimatedVisibility(
            visible = verdict != null && !controller.isOpen,
            enter = fadeIn(tween(200)) + slideInVertically(tween(250)) { -it / 2 },
            exit = fadeOut(tween(300)),
        ) {
            val v = lastShown
            if (v != null)
                PokeHubTheme { VerdictPill(v, Modifier.padding(top = 6.dp)) }
        }
    }
}
