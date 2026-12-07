package me.magnum.melonds.pokehub.ui

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.layout.layout
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import coil.compose.AsyncImage
import coil.compose.rememberAsyncImagePainter
import coil.request.ImageRequest
import kotlinx.serialization.json.JsonObject
import kotlin.math.roundToInt

// PokéHub Emu: Run-Seite (Vorlage RunPage.qml im Desktop-Fork): nächster Kampf mit Level-Cap, Orden, Bilanz, alle
// Story-Kämpfe als Weg, Friedhof. Gestaltung „Weg“ (Variante C, Nico 04.12.2026): Kämpfe an einer senkrechten Linie,
// Orden als große Knoten darauf. Der Weg beginnt immer beim nächsten Kampf („Du bist hier“); Geschafftes eingeklappt.
// Daten: controller.run.page (views::runPage), Trainer-Bilder online aus dem Hub-Boss-Planer.

private val DoneGreen = Color(0xFF50E880)
private val GraveRed = Color(0xFFE0566A)

/** Trainer-Bild aus dem Hub-Boss-Planer (80 × 80 px), [cls] = Trainerklasse wie in den Daten */
private fun trainerSprite(cls: String): String =
    if (cls.isEmpty()) "" else "https://nicoczieczor.github.io/Pokemon-Hub/Bosse/sprites/" + cls.lowercase() + ".png"

private fun fightTitle(f: JsonObject?): String = if (f == null) "" else f.str("kind") + " " + f.str("name")

@Composable
fun RunPage(entry: HubEntry, controller: PokeHubController) {
    val rp = controller.run.obj("page")
    val fights = rp.arr("fights").objects()
    val current = rp.int("next")
    val allDone = fights.isNotEmpty() && current >= fights.size
    val next = if (allDone) null else fights.getOrNull(current)
    // Weg ab dem nächsten Kampf (Nico: der nächste Kampf steht immer ganz oben); Geschafftes eingeklappt darunter
    val cut = minOf(current, fights.size)
    val ahead = fights.drop(cut)
    val behind = fights.take(cut)
    var showDone by entry.state("showDone") { mutableStateOf(false) }
    val graves = rp.arr("graves").objects()
    val goneList = rp.arr("goneList").objects()
    val liveState = controller.live.str("state").ifEmpty { "none" }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(entry.scroll)
            .padding(HubDims.pad),
    ) {
        HeadCard(rp, next, allDone, liveState)

        // ---------- Dein Weg ----------
        val doneCount = if (rp?.containsKey("doneCount") == true) rp.int("doneCount") else cut
        SectionHead("Dein Weg", "$doneCount von ${fights.size} geschafft")
        Spacer(Modifier.height(6.dp))
        ahead.forEachIndexed { i, f ->
            PathStep(
                f = f,
                isNext = i == 0,
                done = i > 0 && f.bool("done"),            // außer der Reihe schon gewonnen (Story-Marker) → grau
                lineTop = i > 0 || current > 0,             // oben am ersten Knoten: davor ist schon etwas geschafft
                lineBottom = i < ahead.size - 1,
                topColor = if (i == 0) HubColors.accent else HubColors.line,
            )
        }

        // Geschafft: eingeklappt, auf Tippen als Weg in Spielreihenfolge (blaue Linie, Orden farbig, Trainer grau)
        if (behind.isNotEmpty()) {
            val shape = RoundedCornerShape(14.dp)
            Row(
                modifier = Modifier
                    .padding(top = if (ahead.isNotEmpty()) 10.dp else 0.dp)
                    .fillMaxWidth()
                    .height(48.dp)
                    .clip(shape)
                    .background(HubColors.window)
                    .border(1.dp, HubColors.line, shape)
                    .clickable { showDone = !showDone }
                    .padding(start = 16.dp, end = 14.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Text(text = "✓", fontSize = 16.sp, fontWeight = FontWeight.Black, color = DoneGreen)
                Text(
                    text = behind.size.toString() + (if (behind.size == 1) " Kampf geschafft" else " Kämpfe geschafft"),
                    fontSize = 14.sp,
                    color = HubColors.text,
                    modifier = Modifier.weight(1f),
                )
                Text(text = if (showDone) "zuklappen" else "anzeigen", fontSize = 13.sp, color = HubColors.accent)
            }
            if (showDone) {
                Spacer(Modifier.height(8.dp))
                behind.forEachIndexed { i, f ->
                    PathStep(
                        f = f,
                        done = true,
                        lineTop = i > 0,
                        lineBottom = i < behind.size - 1,
                        topColor = HubColors.accent,
                        bottomColor = HubColors.accent,
                    )
                }
            }
        }

        // ---------- Friedhof ----------
        SectionHead("Friedhof", "${graves.size} gestorben" + (if (goneList.isNotEmpty()) " · ${goneList.size} verschwunden" else ""))
        Spacer(Modifier.height(8.dp))
        if (graves.isEmpty() && goneList.isEmpty()) {
            Text(
                text = if (rp.bool("hasRun")) "Noch niemand gestorben." else "Tote erscheinen hier, sobald dein Run läuft.",
                fontSize = 13.sp,
                color = HubColors.muted,
            )
        }
        // Gräberfeld: kleine Symbole wie im Team-Menü, grau; Verschwundene neutral. 4 Spalten.
        val cells = graves.map { it to false } + goneList.map { it to true }
        Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
            cells.chunked(4).forEach { row ->
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    row.forEach { (m, gone) -> Grave(m, gone, Modifier.weight(1f)) }
                    repeat(4 - row.size) { Spacer(Modifier.weight(1f)) }
                }
            }
        }
    }
}

// ================= Bausteine =================

/** Kopf: nächster Kampf + Cap, Orden, Bilanz */
@Composable
private fun HeadCard(rp: JsonObject?, next: JsonObject?, allDone: Boolean, liveState: String) {
    val c = HubColors
    val shape = RoundedCornerShape(HubDims.radius)
    val capLevel = rp.int("capLevel")
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(Brush.verticalGradient(listOf(c.cardTop, c.cardBottom)))
            .border(1.dp, c.line, shape)
            .padding(HubDims.pad),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            if (next != null)
                PixelSprite(url = trainerSprite(next.str("cls")), box = 88.dp)
            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                Text(
                    text = if (allDone) "GESCHAFFT" else "NÄCHSTER KAMPF",
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Black,
                    letterSpacing = 1.2.sp,
                    color = c.accent,
                )
                Text(
                    text = if (allDone) "Alle Story-Kämpfe gewonnen" else fightTitle(next),
                    fontSize = 19.sp,
                    fontWeight = FontWeight.Bold,
                    color = c.text,
                )
                if (next != null) {
                    Text(text = next.str("place") + " · Gegner bis Lv " + next.int("ace"), fontSize = 12.sp, color = c.muted)
                }
            }
            if (capLevel > 0) {
                val capShape = RoundedCornerShape(14.dp)
                Column(
                    modifier = Modifier
                        .size(64.dp)
                        .clip(capShape)
                        .background(c.surface)
                        .border(1.dp, c.line, capShape),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.Center,
                ) {
                    Text(text = "LEVEL-CAP", fontSize = 9.sp, fontWeight = FontWeight.Black, letterSpacing = 0.8.sp, color = c.muted)
                    Text(text = capLevel.toString(), fontSize = 26.sp, fontWeight = FontWeight.Black, color = c.accent, lineHeight = 28.sp)
                }
            }
        }

        // Orden in Arenen-Reihenfolge, fehlende grau
        Row(modifier = Modifier.align(Alignment.CenterHorizontally), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            rp.arr("badges").objects().forEach { b ->
                BadgeImage(b.int("bit"), 32.dp, earned = b.bool("earned"))
            }
        }

        // Bilanz (erst, wenn ein Run läuft)
        if (rp.bool("hasRun")) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Stat(rp.int("caught"), "Pokémon", DoneGreen, Modifier.weight(1f))
                Stat(rp.int("dead"), "Tot", GraveRed, Modifier.weight(1f))
                Stat(rp.int("gone"), "Verschwunden", c.muted, Modifier.weight(1f))
            }
        } else {
            Text(
                text = if (liveState == "other") "Die Run-Seite gibt es bisher nur für ${LocalHubInfo.current.gameName}."
                       else "Starte dein Spiel und lade den Spielstand – Orden, Fortschritt und Friedhof kommen dann automatisch.",
                fontSize = 13.sp,
                color = c.muted,
                textAlign = TextAlign.Center,
                modifier = Modifier.fillMaxWidth(),
            )
        }
    }
}

@Composable
private fun Stat(n: Int, label: String, color: Color, modifier: Modifier = Modifier) {
    val shape = RoundedCornerShape(12.dp)
    Column(
        modifier = modifier
            .height(54.dp)
            .clip(shape)
            .background(HubColors.surface)
            .border(1.dp, HubColors.line, shape),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.Center,
    ) {
        Text(text = n.toString(), fontSize = 20.sp, fontWeight = FontWeight.Black, color = color, lineHeight = 22.sp)
        Text(text = label, fontSize = 11.sp, color = HubColors.muted)
    }
}

/** Orden-Bild (glatt skaliert wie am Desktop – die Bilder sind groß), fehlende grau und dunkler */
@Composable
fun BadgeImage(bit: Int, size: androidx.compose.ui.unit.Dp, earned: Boolean = true) {
    AsyncImage(
        model = badgeUrl(bit).ifEmpty { null },
        contentDescription = null,
        contentScale = ContentScale.Fit,
        colorFilter = if (earned) null else GreyMissing,
        modifier = Modifier.size(size),
    )
}

/** Kleine Abschnitts-Überschrift (Hub .section-kicker) mit Zusatz rechts */
@Composable
private fun SectionHead(text: String, extra: String) {
    Row(modifier = Modifier.fillMaxWidth().padding(top = 22.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(
            text = text.uppercase(),
            fontSize = 11.sp,
            fontWeight = FontWeight.Black,
            letterSpacing = 1.2.sp,
            color = HubColors.accent,
            modifier = Modifier.weight(1f),
        )
        Text(text = extra, fontSize = 12.sp, color = HubColors.muted)
    }
}

/**
 * Ein Kampf auf dem Weg: links die Linie mit Knoten (Arena = Orden groß auf der Linie), rechts Trainer, Name, Ort, Cap.
 * [done]: geschafft (Orden farbig, Trainer grau); [isNext]: „Du bist hier“
 */
@Composable
private fun PathStep(
    f: JsonObject,
    done: Boolean = false,
    isNext: Boolean = false,
    lineTop: Boolean = false,
    lineBottom: Boolean = false,
    topColor: Color = HubColors.line,
    bottomColor: Color = HubColors.line,
) {
    val c = HubColors
    val gym = f.int("badge") >= 0 && f.containsKey("badge")
    Row(modifier = Modifier.fillMaxWidth().height(IntrinsicSize.Min), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        // Linie + Knoten
        Box(
            modifier = Modifier
                .width(44.dp)
                .fillMaxHeight()
                .heightIn(min = 60.dp)
                .drawBehind {
                    val w = 3.dp.toPx()
                    val x = 21.dp.toPx()
                    if (lineTop) drawRect(topColor, Offset(x, 0f), Size(w, size.height / 2))
                    if (lineBottom) drawRect(bottomColor, Offset(x, size.height / 2), Size(w, size.height / 2))
                },
            contentAlignment = Alignment.Center,
        ) {
            if (gym) {
                Box(
                    modifier = Modifier
                        .size(38.dp)
                        .clip(CircleShape)
                        .background(c.window)
                        .border(if (isNext) 3.dp else 2.dp, if (done || isNext) c.accent else c.line, CircleShape),
                    contentAlignment = Alignment.Center,
                ) {
                    BadgeImage(f.int("badge"), 28.dp, earned = done)
                }
            } else {
                val node = if (isNext) 18.dp else 12.dp
                Box(
                    modifier = Modifier
                        .size(node)
                        .clip(CircleShape)
                        .background(if (done) c.accent else c.bg)
                        .border(if (isNext) 4.dp else 2.dp, if (done || isNext) c.accent else c.line, CircleShape)
                )
            }
        }

        // Karte
        val shape = RoundedCornerShape(12.dp)
        Row(
            modifier = Modifier
                .weight(1f)
                .padding(vertical = 3.dp)
                .clip(shape)
                .background(if (isNext) c.tint(c.window, c.accent, 0.12f) else if (gym) c.window else c.bg)
                .border(if (isNext) 2.dp else 1.dp, if (isNext) c.accent else if (gym) c.line else c.bg, shape)
                .padding(start = 6.dp, end = 10.dp, top = 6.dp, bottom = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            TrainerPortrait(f.str("cls"), grey = done)
            Column(modifier = Modifier.weight(1f)) {
                if (isNext) {
                    Text(text = "DU BIST HIER", fontSize = 10.sp, fontWeight = FontWeight.Black, letterSpacing = 1.sp, color = c.accent)
                }
                Text(text = fightTitle(f), fontSize = 14.sp, fontWeight = FontWeight.Bold, color = if (done) c.muted else c.text)
                Text(text = f.str("place") + " · bis Lv " + f.int("ace"), fontSize = 11.sp, color = c.muted)
            }
            CapChip(f.int("cap"))
        }
    }
}

/**
 * Trainer-Bild als Ausschnitt (Kopf und Oberkörper) wie am Desktop: aus dem 80 × 80-Bild der Bereich ab (16, 2),
 * 48 × 48 Bildpunkte – hier in einem ganzzahligen Vielfachen (am Pixel 8: 3×), damit die Pixelgrafik scharf bleibt.
 */
@Composable
private fun TrainerPortrait(cls: String, grey: Boolean) {
    val context = LocalContext.current
    val density = LocalDensity.current
    val s = density.density.roundToInt().coerceAtLeast(1)
    val url = trainerSprite(cls)
    val request = remember(url) {
        ImageRequest.Builder(context).data(url.ifEmpty { null }).size(coil.size.Size.ORIGINAL).build()
    }
    val painter = rememberAsyncImagePainter(model = request, filterQuality = FilterQuality.None)
    with(density) {
        Box(modifier = Modifier.size((48 * s).toDp()).clipToBounds()) {
            Image(
                painter = painter,
                contentDescription = null,
                contentScale = ContentScale.FillBounds,
                colorFilter = if (grey) GreyFaint else null,
                // Bild fest 80·s groß messen, aber nur 48·s Platz belegen und um (16, 2)·s nach links oben schieben
                modifier = Modifier.layout { measurable, _ ->
                    val placeable = measurable.measure(Constraints.fixed(80 * s, 80 * s))
                    layout(48 * s, 48 * s) { placeable.place(-16 * s, -2 * s) }
                },
            )
        }
    }
}

/** Level-Cap als kleine Plakette */
@Composable
private fun CapChip(cap: Int) {
    if (cap <= 0)
        return
    val shape = RoundedCornerShape(12.dp)
    Box(
        modifier = Modifier
            .height(24.dp)
            .clip(shape)
            .background(HubColors.surface)
            .border(1.dp, HubColors.line, shape)
            .padding(horizontal = 8.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text = "Cap $cap", fontSize = 12.sp, fontWeight = FontWeight.Bold, color = HubColors.accent)
    }
}

/** Grab im Gräberfeld: Symbol grau, Name, ☠ Lv, Fangort; Verschwundene neutral („weg“) */
@Composable
private fun Grave(m: JsonObject, gone: Boolean, modifier: Modifier = Modifier) {
    val shape = RoundedCornerShape(12.dp)
    Column(
        modifier = modifier
            .clip(shape)
            .background(if (gone) HubColors.window else HubColors.tint(HubColors.window, GraveRed, 0.12f))
            .border(1.dp, if (gone) HubColors.line else HubColors.tint(HubColors.window, GraveRed, 0.45f), shape)
            .padding(horizontal = 4.dp, vertical = 7.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(1.dp),
    ) {
        MonIcon(m, scale = 2, grey = true)
        Text(text = m.str("name"), fontSize = 12.sp, fontWeight = FontWeight.Bold, color = HubColors.text, textAlign = TextAlign.Center)
        Text(
            text = (if (gone) "weg · " else "☠ ") + "Lv " + m.int("level"),
            fontSize = 11.sp,
            color = if (gone) HubColors.muted else GraveRed,
            textAlign = TextAlign.Center,
        )
        if (!gone && m.str("place").isNotEmpty()) {
            Text(text = m.str("place"), fontSize = 10.sp, color = HubColors.muted, textAlign = TextAlign.Center, lineHeight = 12.sp)
        }
    }
}
