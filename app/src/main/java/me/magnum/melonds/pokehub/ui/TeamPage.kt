package me.magnum.melonds.pokehub.ui

import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.LinearOutSlowInEasing
import androidx.compose.animation.core.animate
import androidx.compose.animation.core.tween
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.LocalIndication
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.State
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.input.nestedscroll.NestedScrollConnection
import androidx.compose.ui.input.nestedscroll.NestedScrollSource
import androidx.compose.ui.input.nestedscroll.nestedScroll
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.Velocity
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.jsonArray
import me.magnum.melonds.R
import me.magnum.melonds.pokehub.PokeHubNative
import kotlin.math.roundToInt

// PokéHub Emu: Team & Boxen live aus dem Spiel (Vorlage TeamPage.qml im Desktop-Fork). Aufbau wie das Team-Menü in
// Platin: 2 × 3 Kacheln mit Symbol, Name, Level und KP-Balken. Antippen zeigt die Details (Schublade von unten).
// Im Kampf kommen die Werte aus der Kampf-Kopie des Spiels (Rand in Akzentfarbe, oben „Kampf läuft“).

/** Auswahl der Team-Seite – bleibt erhalten, solange die Seite im Stapel liegt */
private class TeamState {
    var view by mutableStateOf("team")
    var box by mutableIntStateOf(-1)                       // -1 = die Box, die im Spiel gerade offen ist

    // Schublade: offen/zu und welches Pokémon (Schlüssel + Stand beim Antippen, falls es danach verschwindet)
    var detailOpen by mutableStateOf(false)
    var detailKey by mutableStateOf("")
    var detailSnapshot by mutableStateOf<JsonObject?>(null)
    var confirmRevive by mutableStateOf(false)
    var confirmDead by mutableStateOf(false)               // Rückfrage „Als tot markieren?“ offen
    var detailScroll = ScrollState(0)
    var sheetDrag by mutableFloatStateOf(0f)              // wie weit die Schublade gerade nach unten gezogen ist (px)

    fun show(m: JsonObject) {
        detailSnapshot = m
        detailKey = m.str("key")
        confirmRevive = false
        confirmDead = false
        detailScroll = ScrollState(0)
        sheetDrag = 0f
        detailOpen = true
    }

    fun hide() {
        detailOpen = false
        confirmRevive = false
        confirmDead = false
    }
}

private val LiveGreen = Color(0xFF50E880)
private val BattleOrange = Color(0xFFFF7A45)
private val OverOrange = Color(0xFFFF9944)
private val ReviveRed = Color(0xFFFF8F9F)

@Composable
fun TeamPage(entry: HubEntry, controller: PokeHubController) {
    val s = entry.state("team") { TeamState() }
    val live = controller.live
    val state = live.str("state").ifEmpty { "none" }
    val showData = (state == "live" || state == "lost") && live?.containsKey("party") == true

    // Run (Tote bleiben tot, auch nach dem Heilen) und Level-Cap des nächsten Kampfes
    val summary = controller.run.obj("summary")
    val dead = summary.obj("dead")
    val cap = summary.obj("cap")
    fun deathOf(m: JsonObject?): JsonObject? = m?.let { dead.obj(it.str("key")) }

    val party = live.arr("party").objects()
    val daycare = live.arr("daycare").objects()
    val boxCount = live.arr("boxNames")?.size ?: 0
    val shownBox = if (s.box >= 0) s.box else live.int("currentBox")
    val boxMons by rememberBox(controller.liveCount, shownBox, showData && s.view == "boxes")

    BoxWithConstraints(modifier = Modifier.fillMaxSize()) {
        val pageHeight = maxHeight
        if (!showData) {
            NoData(state, live)
        } else {
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .verticalScroll(entry.scroll)
                    .padding(HubDims.pad),
                verticalArrangement = Arrangement.spacedBy(HubDims.gap),
            ) {
                Segmented(
                    options = listOf(SegOption("team", "Team"), SegOption("boxes", "Boxen")),
                    current = s.view,
                    onPick = { s.view = it },
                    modifier = Modifier.align(Alignment.CenterHorizontally),
                )

                // Wer, wie viele Orden, live / im Kampf / letzter Stand
                Row(
                    modifier = Modifier.align(Alignment.CenterHorizontally),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    val trainer = live.obj("trainer")
                    if (trainer != null)
                        Text(text = trainer.str("name") + " · " + trainer.int("badges") + " Orden", fontSize = 13.sp, color = HubColors.muted)
                    LiveChip(lost = state == "lost", inBattle = live.bool("inBattle"))
                }
                if (state == "lost") {
                    Text(
                        text = "Der Spielstand ist gerade nicht lesbar (Titelbild, Reset?). Angezeigt wird der letzte Stand.",
                        fontSize = 12.sp,
                        color = HubColors.muted,
                        textAlign = TextAlign.Center,
                        modifier = Modifier.fillMaxWidth(),
                    )
                }

                if (s.view == "team") {
                    if (cap != null)
                        CapBox(cap)
                    // 2 × 3 Kacheln
                    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                        party.chunked(2).forEach { pair ->
                            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                                pair.forEach { m ->
                                    MonTile(m, deathOf(m), cap?.int("level"), onClick = { s.show(m) }, modifier = Modifier.weight(1f))
                                }
                                if (pair.size < 2)
                                    Spacer(Modifier.weight(1f))
                            }
                        }
                    }
                } else {
                    // Boxen: Name mit Pfeilen, 6 × 5 Plätze
                    Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        ArrowButton("‹") { s.box = (shownBox + boxCount - 1) % maxOf(1, boxCount) }
                        Text(
                            text = (live.arr("boxNames")?.getOrNull(shownBox) as? kotlinx.serialization.json.JsonPrimitive)?.content ?: "",
                            fontSize = 16.sp,
                            fontWeight = FontWeight.Bold,
                            color = HubColors.text,
                            textAlign = TextAlign.Center,
                            modifier = Modifier.weight(1f),
                        )
                        ArrowButton("›") { s.box = (shownBox + 1) % maxOf(1, boxCount) }
                    }
                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        boxMons.chunked(6).forEach { row ->
                            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                                row.forEach { m -> BoxCell(m, dead = deathOf(m) != null, onClick = { if (m != null) s.show(m) }, modifier = Modifier.weight(1f)) }
                                repeat(6 - row.size) { Spacer(Modifier.weight(1f)) }
                            }
                        }
                    }
                }

                Text(
                    text = "Boxen: " + live.int("boxed") + " Pokémon · Pension: " +
                        (if (daycare.isNotEmpty()) daycare.joinToString(", ") { it.str("nick") + " Lv " + it.int("levelNow") } else "leer"),
                    fontSize = 12.sp,
                    color = HubColors.muted,
                    textAlign = TextAlign.Center,
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(top = 4.dp),
                )
            }
        }

        // ── Details (Schublade von unten) ── Zurück-Geste schließt erst die Schublade, Tippen daneben auch.
        // Gezeigt wird immer der neueste Stand des Pokémon (KP im Kampf laufen mit), sonst der beim Antippen.
        val detail = (party + boxMons.filterNotNull() + daycare).firstOrNull { it.str("key") == s.detailKey } ?: s.detailSnapshot
        BackHandler(enabled = s.detailOpen) { s.hide() }
        if (s.detailOpen) {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .pointerInput(Unit) { detectTapGestures { s.hide() } }
            )
        }
        AnimatedVisibility(
            visible = s.detailOpen && detail != null,
            modifier = Modifier.align(Alignment.BottomCenter),
            enter = slideInVertically(tween(180, easing = LinearOutSlowInEasing)) { it },
            exit = slideOutVertically(tween(140, easing = FastOutSlowInEasing)) { it },
        ) {
            if (detail != null) {
                DetailSheet(
                    m = detail,
                    death = deathOf(detail),
                    s = s,
                    maxHeight = pageHeight * 0.88f,
                    onRevive = { PokeHubNative.reviveMon(detail.str("key")); s.confirmRevive = false },
                    onMarkDead = { PokeHubNative.markDead(detail.str("key")); s.confirmDead = false },
                    onPokedex = {
                        s.hide()
                        controller.openPokemon(detail.int("species"), detail.int("form"), detail.bool("female"))
                    },
                )
            }
        }
    }
}

/** Eine Box aus dem Kern, im Hintergrund geladen; bei neuem Live-Stand oder anderer Box neu. Leere Plätze = null. */
@Composable
private fun rememberBox(liveCount: Long, box: Int, enabled: Boolean): State<List<JsonObject?>> =
    produceState<List<JsonObject?>>(initialValue = emptyList(), liveCount, box, enabled) {
        if (!enabled)
            return@produceState
        value = withContext(Dispatchers.Default) {
            runCatching { Json.parseToJsonElement(PokeHubNative.boxJson(box)).jsonArray.map { it as? JsonObject } }.getOrNull()
        } ?: emptyList()
    }

fun JsonArray?.objects(): List<JsonObject> = this?.mapNotNull { it as? JsonObject } ?: emptyList()

// ── Kein Stand: kurzer Hinweis statt leerer Seite ──

@Composable
private fun NoData(state: String, live: JsonObject?) {
    val gameName = LocalHubInfo.current.gameName
    Box(modifier = Modifier.fillMaxSize().padding(horizontal = HubDims.pad * 2), contentAlignment = Alignment.Center) {
        Column(horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(HubDims.gap)) {
            IconCircle(icon = R.drawable.pokehub_ic_team, size = 72.dp, iconSize = 36.dp, base = HubColors.bg)
            Text(
                text = when (state) {
                    "other" -> "Nur $gameName"
                    "search" -> "Suche deinen Spielstand …"
                    else -> "Kein Spiel läuft"
                },
                fontSize = 20.sp,
                fontWeight = FontWeight.SemiBold,
                color = HubColors.text,
                textAlign = TextAlign.Center,
            )
            Text(
                text = buildAnnotatedString {
                    when (state) {
                        "other" -> {
                            append("Geladen ist ")
                            withStyle(SpanStyle(fontWeight = FontWeight.Bold)) { append(live.obj("game").str("name").ifEmpty { "ein anderes Spiel" }) }
                            append(". Team und Boxen gibt es bisher nur für $gameName.")
                        }
                        "search" -> append("Lade deinen Spielstand im Spiel („Weiter“). Das Team erscheint, sobald mindestens ein Pokémon dabei ist.")
                        else -> append("Starte $gameName und lade deinen Spielstand – dann erscheint dein Team hier, live.")
                    }
                },
                fontSize = 14.sp,
                color = HubColors.muted,
                textAlign = TextAlign.Center,
            )
        }
    }
}

// ── Kopf ──

@Composable
private fun LiveChip(lost: Boolean, inBattle: Boolean) {
    val dot = if (lost) HubColors.muted else if (inBattle) BattleOrange else LiveGreen
    Row(
        modifier = Modifier
            .height(22.dp)
            .clip(RoundedCornerShape(11.dp))
            .background(HubColors.tint(HubColors.bg, dot, 0.2f))
            .padding(horizontal = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(5.dp),
    ) {
        Box(Modifier.size(7.dp).clip(CircleShape).background(dot))
        Text(
            text = if (lost) "Letzter Stand" else if (inBattle) "Kampf läuft" else "Live",
            fontSize = 11.sp,
            fontWeight = FontWeight.Bold,
            color = HubColors.tint(HubColors.text, dot, 0.6f),
        )
    }
}

/** Level-Cap des nächsten Kampfes; Warnung, wenn ein Team-Pokémon drüber ist */
@Composable
private fun CapBox(cap: JsonObject) {
    val over = cap.arr("over")?.size ?: 0
    val tone = if (over > 0) OverOrange else HubColors.accent
    val shape = RoundedCornerShape(12.dp)
    val name = cap.str("name")
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(HubColors.tint(HubColors.window, tone, if (over > 0) 0.16f else 0.08f))
            .border(1.dp, HubColors.tint(HubColors.window, tone, if (over > 0) 0.6f else 0.3f), shape)
            .padding(horizontal = 12.dp, vertical = 8.dp),
        verticalArrangement = Arrangement.spacedBy(2.dp),
    ) {
        Text(
            text = buildAnnotatedString {
                append("Level-Cap ")
                withStyle(SpanStyle(fontWeight = FontWeight.Bold)) { append(cap.int("level").toString()) }
                append(" · $name")
                if (cap.bool("final") && !name.contains("Champ"))
                    append(" (Top Vier)")
            },
            fontSize = 13.sp,
            color = HubColors.text,
        )
        if (over > 0) {
            Text(
                text = "▲ $over" + (if (over == 1) " Pokémon ist" else " Pokémon sind") + " drüber",
                fontSize = 12.sp,
                fontWeight = FontWeight.SemiBold,
                color = Color(0xFFFFB37A),
            )
        }
    }
}

// ── Kachel wie im Team-Menü des Spiels ──

@Composable
private fun MonTile(mon: JsonObject, death: JsonObject?, capLevel: Int?, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val fainted = mon.bool("fainted")
    val isDead = death != null
    val fromBattle = mon.bool("fromBattle")
    val egg = mon.bool("egg")
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val shape = RoundedCornerShape(14.dp)
    val c = HubColors
    val borderColor = when {
        isDead -> c.tint(c.window, DeadRed, 0.7f)
        fainted -> c.tint(c.window, FaintRed, 0.55f)
        fromBattle -> c.accent
        else -> c.line
    }
    val top = when {
        isDead -> c.tint(c.cardTop, Color.Black, 0.45f)
        fainted -> c.tint(c.cardTop, FaintRed, 0.20f)
        pressed -> c.windowHover
        else -> c.cardTop
    }
    val bottom = when {
        isDead -> c.tint(c.cardBottom, Color.Black, 0.45f)
        fainted -> c.tint(c.cardBottom, FaintRed, 0.12f)
        else -> c.cardBottom
    }

    // Nicht beschnitten: Das Symbol darf wie am Desktop ein Stück über den linken Rand ragen
    Box(modifier = modifier.height(112.dp)) {
        Box(
            modifier = Modifier
                .matchParentSize()
                .clip(shape)
                .background(Brush.verticalGradient(listOf(top, bottom)))
                .border(if (fromBattle && !isDead) 2.dp else 1.dp, borderColor, shape)
                .clickable(interactionSource = interaction, indication = LocalIndication.current, onClick = onClick)
        )
        // Symbol auf einem Kreis (wie der Ball hinter dem Symbol im Spiel)
        Box(
            modifier = Modifier
                .offset(10.dp, 12.dp)
                .size(50.dp)
                .clip(CircleShape)
                .background(if (isDead) c.tint(c.window, Color.Black, 0.3f) else c.tint(c.window, if (fainted) FaintRed else c.accent, 0.12f))
        )
        MonIcon(mon, scale = 2, grey = fainted || isDead, modifier = Modifier.offset((-5).dp, 7.dp))

        // Name, Geschlecht, Level, Status
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(start = 68.dp, top = 14.dp, end = 10.dp),
            verticalArrangement = Arrangement.spacedBy(2.dp),
        ) {
            Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                Text(
                    text = mon.str("nick"),
                    fontSize = 14.sp,
                    fontWeight = FontWeight.Bold,
                    color = if (fainted || isDead) c.muted else c.text,
                    modifier = Modifier.weight(1f),
                )
                GenderMark(if (egg) 2 else mon.int("gender"))
            }
            if (!egg) {
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
                    // Über dem Level-Cap: Level orange mit Pfeil (Nico: Cap-Info direkt am Pokémon)
                    val overCap = !isDead && capLevel != null && mon.int("level") > capLevel
                    Text(
                        text = "Lv " + mon.int("level") + (if (overCap) " ▲" else ""),
                        fontSize = 12.sp,
                        fontWeight = if (overCap) FontWeight.Bold else FontWeight.SemiBold,
                        color = if (overCap) OverOrange else c.muted,
                    )
                    if (mon.bool("shiny"))
                        Text(text = "✦", fontSize = 12.sp, color = c.highlight)
                    StatusBadge(if (isDead) "☠ TOT" else if (fainted) "K.O." else mon.str("status"))
                }
            }
        }

        // KP-Balken über die ganze Breite – bei Toten stattdessen, mit welchem Level sie gestorben sind
        // (nach dem Pokémon-Center wären die KP sonst wieder voll)
        if (!egg && !isDead) {
            HpBar(mon, Modifier.align(Alignment.BottomStart).fillMaxWidth().padding(10.dp))
        }
        if (isDead) {
            Text(
                text = "Gestorben mit Lv " + death.int("level"),
                fontSize = 12.sp,
                fontStyle = FontStyle.Italic,
                color = c.tint(c.muted, DeadRed, 0.35f),
                modifier = Modifier.align(Alignment.BottomStart).padding(12.dp),
            )
        }
    }
}

// ── Platz in einer Box ──

// Tot laut Run (z. B. Friedhof-Box, von Hand markiert): dunkel wie die tote Team-Kachel, Symbol grau, ☠ in der Ecke –
// so sieht man beim Markieren einer ganzen Friedhof-Box, wer schon erledigt ist.
@Composable
private fun BoxCell(mon: JsonObject?, dead: Boolean, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val shape = RoundedCornerShape(10.dp)
    val c = HubColors
    Box(
        modifier = modifier
            .height(52.dp)
            .clip(shape)
            .background(
                when {
                    mon == null -> c.tint(c.bg, c.window, 0.6f)
                    dead -> c.tint(c.surface, Color.Black, 0.45f)
                    else -> c.surface
                }
            )
            .border(1.dp, if (dead) c.tint(c.window, DeadRed, 0.7f) else c.line, shape)
            .then(if (mon != null) Modifier.clickable(onClick = onClick) else Modifier),
        contentAlignment = Alignment.Center,
    ) {
        if (mon != null)
            MonIcon(mon, scale = 1, grey = dead)
        if (dead)
            Text(
                text = "☠",
                fontSize = 11.sp,
                color = c.tint(c.muted, DeadRed, 0.6f),
                modifier = Modifier
                    .align(Alignment.TopEnd)
                    .padding(top = 2.dp, end = 5.dp),
            )
    }
}

// ── Bausteine ──

/**
 * Kleines Pokémon-Symbol (40 × 30, scharf in ganzen Vielfachen). Form ohne eigenes Symbol → Grundform.
 * [scale] 2 = Team-Kachel, 1 = Box (etwas größerer Kasten, damit am Handy 3× passt).
 */
@Composable
fun MonIcon(mon: JsonObject, scale: Int, modifier: Modifier = Modifier, grey: Boolean = false) {
    val species = mon.int("species").toString()
    val id = mon.str("sprite").ifEmpty { species }
    val width = if (scale >= 2) 80.dp else 48.dp
    val height = if (scale >= 2) 60.dp else 36.dp
    PixelSprite(
        url = iconUrl(id),
        width = width,
        height = height,
        modifier = modifier,
        fallbackUrl = if (id != species && id != "egg") iconUrl(species) else "",
        filter = if (grey) GreyFaint else null,
    )
}

@Composable
private fun GenderMark(gender: Int) {
    if (gender == 2)
        return
    Text(
        text = if (gender == 1) "♀" else "♂",
        fontSize = 14.sp,
        fontWeight = FontWeight.Bold,
        color = Color(if (gender == 1) 0xFFFF7EB0 else 0xFF6CB6FF),
    )
}

@Composable
private fun StatusBadge(label: String) {
    if (label.isEmpty())
        return
    Box(
        modifier = Modifier
            .height(17.dp)
            .clip(RoundedCornerShape(5.dp))
            .background(HubColors.tint(HubColors.window, statusColor(label), 0.75f))
            .padding(horizontal = 5.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text = label, fontSize = 10.sp, fontWeight = FontWeight.Black, color = Color.White, lineHeight = 10.sp)
    }
}

@Composable
private fun HpBar(mon: JsonObject, modifier: Modifier = Modifier) {
    val hp = mon.int("hp")
    val maxHp = mon.int("maxHp")
    val ratio = if (maxHp > 0) (hp.toFloat() / maxHp).coerceIn(0f, 1f) else 0f
    Column(modifier = modifier, verticalArrangement = Arrangement.spacedBy(3.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(text = "KP", fontSize = 10.sp, fontWeight = FontWeight.Black, color = HubColors.muted)
            val barShape = RoundedCornerShape(4.dp)
            Box(
                modifier = Modifier
                    .weight(1f)
                    .height(8.dp)
                    .clip(barShape)
                    .background(HubColors.tint(HubColors.bg, Color.Black, 0.25f))
                    .border(1.dp, HubColors.line, barShape)
                    .padding(1.dp)
            ) {
                if (ratio > 0f) {
                    Box(
                        modifier = Modifier
                            .widthIn(min = 4.dp)
                            .fillMaxWidth(ratio)
                            .fillMaxHeight()
                            .clip(RoundedCornerShape(3.dp))
                            .background(hpColor(ratio * 100.0))
                    )
                }
            }
        }
        Text(
            text = "$hp / $maxHp",
            fontSize = 12.sp,
            fontWeight = FontWeight.Bold,
            fontFamily = FontFamily.Monospace,
            color = if (mon.bool("fainted")) HubColors.tint(HubColors.window, FaintRed, 0.9f) else HubColors.text,
            modifier = Modifier.align(Alignment.End),
        )
    }
}

@Composable
private fun ArrowButton(text: String, onClick: () -> Unit) {
    Box(
        modifier = Modifier
            .size(48.dp)
            .clip(CircleShape)
            .clickable(onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Text(text = text, fontSize = 22.sp, color = HubColors.text)
    }
}

// ── Details ──

/**
 * Schublade nach unten ziehen zum Schließen (Nico): Steht der Inhalt ganz oben, schiebt der restliche Zug nach unten
 * die Schublade mit dem Finger mit; zurück nach oben schiebt sie erst wieder hoch, dann scrollt der Inhalt. Beim
 * Loslassen: weit genug unten (≥ 120 dp) oder schnell nach unten gewischt → zu, sonst federt sie zurück.
 */
@Composable
private fun rememberSheetDrag(s: TeamState): NestedScrollConnection {
    val density = LocalDensity.current
    return remember(s, density) {
        val closeDistance = with(density) { 120.dp.toPx() }
        val closeSpeed = with(density) { 900.dp.toPx() }   // pro Sekunde
        object : NestedScrollConnection {
            override fun onPreScroll(available: Offset, source: NestedScrollSource): Offset {
                if (available.y < 0f && s.sheetDrag > 0f) {
                    val used = maxOf(available.y, -s.sheetDrag)
                    s.sheetDrag += used
                    return Offset(0f, used)
                }
                return Offset.Zero
            }

            override fun onPostScroll(consumed: Offset, available: Offset, source: NestedScrollSource): Offset {
                if (available.y > 0f && source == NestedScrollSource.UserInput) {
                    s.sheetDrag += available.y
                    return Offset(0f, available.y)
                }
                return Offset.Zero
            }

            override suspend fun onPreFling(available: Velocity): Velocity {
                if (s.sheetDrag <= 0f)
                    return Velocity.Zero
                if (s.sheetDrag >= closeDistance || available.y >= closeSpeed)
                    s.hide()   // fährt von der gezogenen Stelle aus nach unten raus
                else
                    animate(s.sheetDrag, 0f, animationSpec = tween(160)) { v, _ -> s.sheetDrag = v }
                return available
            }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun DetailSheet(
    m: JsonObject,
    death: JsonObject?,
    s: TeamState,
    maxHeight: androidx.compose.ui.unit.Dp,
    onRevive: () -> Unit,
    onMarkDead: () -> Unit,
    onPokedex: () -> Unit,
) {
    val c = HubColors
    val egg = m.bool("egg")
    val types = LocalHubTypes.current
    val shape = RoundedCornerShape(topStart = 20.dp, topEnd = 20.dp)
    val dragToClose = rememberSheetDrag(s)
    Column(
        modifier = Modifier
            .offset { IntOffset(0, s.sheetDrag.roundToInt()) }
            .fillMaxWidth()
            .heightIn(max = maxHeight)
            .nestedScroll(dragToClose)
            .clip(shape)
            .background(c.window)
            .border(1.dp, c.tint(c.line, c.accent, 0.4f), shape)   // klar abgesetzt, ohne Schleier dahinter
            .verticalScroll(s.detailScroll)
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

        // Kopf: großes Sprite, Name, Art, Typen
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            PixelSprite(
                url = if (egg) iconUrl("egg") else spriteUrl(m.str("sprite"), m.bool("female")),
                box = 96.dp,
                filter = if (m.bool("fainted") || death != null) GreyFaint else null,
            )
            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text(text = m.str("nick"), fontSize = 20.sp, fontWeight = FontWeight.Bold, color = c.text, modifier = Modifier.weight(1f))
                    GenderMark(if (egg) 2 else m.int("gender"))
                }
                Text(
                    text = if (egg) "Ei" else m.str("name") + (if (m.str("formName").isNotEmpty()) " (" + m.str("formName") + ")" else "") +
                        " · Lv " + m.int("level") + (if (m.bool("shiny")) "  ✦" else ""),
                    fontSize = 13.sp,
                    color = c.muted,
                )
                if (!egg) {
                    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                        m.arr("types")?.forEach { t ->
                            val id = (t as? kotlinx.serialization.json.JsonPrimitive)?.content?.toIntOrNull() ?: return@forEach
                            TypeChip(typeId = id, text = types.nameOf(id).ifEmpty { "???" }, small = true)
                        }
                    }
                }
            }
        }

        // Tot laut Run: Hinweis + von Hand zurücknehmen (Nico: K.O. = sofort tot, aber rücknehmbar). Rückfrage in der
        // Schublade statt eines Dialogs (ein Dialog ist ein eigenes Fenster über dem Spiel).
        if (death != null) {
            val boxShape = RoundedCornerShape(12.dp)
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(boxShape)
                    .background(c.tint(c.window, DeadRed, 0.22f))
                    .border(1.dp, c.tint(c.window, DeadRed, 0.7f), boxShape)
                    .padding(start = 12.dp, end = 4.dp, top = 6.dp, bottom = 6.dp),
                verticalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                if (!s.confirmRevive) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text(
                            text = buildAnnotatedString {
                                withStyle(SpanStyle(fontWeight = FontWeight.Bold)) { append("☠ Tot") }
                                append(" – gestorben mit Lv " + death.int("level") + " (Spielzeit " + death.str("time") + ")")
                            },
                            fontSize = 13.sp,
                            color = c.text,
                            modifier = Modifier.weight(1f),
                        )
                        TextAction("Zurücknehmen", ReviveRed) { s.confirmRevive = true }
                    }
                } else {
                    Text(text = "Tod zurücknehmen?", fontSize = 16.sp, fontWeight = FontWeight.Bold, color = c.text, modifier = Modifier.padding(top = 4.dp))
                    Text(
                        text = m.str("nick") + " gilt dann wieder als lebendig. Nur machen, wenn der K.O. nicht zählen soll.",
                        fontSize = 14.sp,
                        color = c.text,
                        modifier = Modifier.padding(end = 8.dp),
                    )
                    Row(modifier = Modifier.align(Alignment.End)) {
                        TextAction("Abbrechen", c.muted) { s.confirmRevive = false }
                        TextAction("Zurücknehmen", ReviveRed, onRevive)
                    }
                }
            }
        }

        // KP + Status
        if (!egg && death == null) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                HpBar(m, Modifier.weight(1f))
                StatusBadge(if (m.bool("fainted")) "K.O." else m.str("status"))
            }
        }

        // Eckdaten
        if (!egg) {
            val level = m.int("level")
            val expNext = m.dbl("expNext")
            val toNext = if (expNext > 0) maxOf(0.0, expNext - m.dbl("exp")).toLong().toString() else "—"
            Row(modifier = Modifier.height(IntrinsicSize.Min), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Fact("Item", m.str("item").ifEmpty { "—" }, Modifier.weight(1f).fillMaxHeight())
                Fact("Wesen", m.str("nature").ifEmpty { "—" }, Modifier.weight(1f).fillMaxHeight())
            }
            Row(modifier = Modifier.height(IntrinsicSize.Min), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Fact("Fähigkeit", m.str("ability").ifEmpty { "—" }, Modifier.weight(1f).fillMaxHeight())
                Fact("EP bis Lv " + minOf(100, level + 1), toNext, Modifier.weight(1f).fillMaxHeight())
            }

            // Attacken
            Kicker("Attacken")
            m.arr("moves").objects().forEach { mv ->
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    Box(
                        Modifier
                            .size(6.dp, 24.dp)
                            .clip(RoundedCornerShape(3.dp))
                            .background(HubTypeColors.of(mv.int("type")))
                    )
                    Text(text = mv.str("name"), fontSize = 14.sp, color = c.text, modifier = Modifier.weight(1f))
                    Text(
                        text = "AP " + mv.int("pp") + "/" + mv.int("maxPp"),
                        fontSize = 12.sp,
                        fontFamily = FontFamily.Monospace,
                        color = if (mv.int("pp") == 0) FaintRed else c.muted,
                    )
                }
            }
        }

        // Fang
        Kicker("Fang")
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            val ballKey = m.str("ballKey")
            if (ballKey.isNotEmpty())
                PixelSprite(url = itemSpriteUrl(ballKey), box = 32.dp)
            Text(
                text = buildAnnotatedString {
                    val parts = mutableListOf<() -> Unit>()
                    val eggLoc = m.str("eggLocation")
                    val metLoc = m.str("metLocation")
                    fun bold(t: String) = withStyle(SpanStyle(fontWeight = FontWeight.Bold)) { append(t) }
                    if (eggLoc.isNotEmpty()) parts += { append("Ei aus "); bold(eggLoc) }
                    if (metLoc.isNotEmpty()) parts += { append(if (eggLoc.isNotEmpty()) "geschlüpft in " else "gefangen in "); bold(metLoc) }
                    if (eggLoc.isEmpty() && m.int("metLevel") > 0) parts += { append("mit Lv " + m.int("metLevel")) }
                    if (m.str("ball").isNotEmpty()) parts += { append("im " + m.str("ball")) }
                    if (m.str("metDate").isNotEmpty()) parts += { append("am " + m.str("metDate")) }
                    if (parts.isEmpty()) append("—")
                    parts.forEachIndexed { i, p -> if (i > 0) append(" "); p() }
                },
                fontSize = 13.sp,
                color = c.text,
                modifier = Modifier.weight(1f),
            )
        }
        Text(
            text = "Trainer: " + m.str("ot").ifEmpty { "?" } + " (ID " + (m.int("tid").takeIf { it > 0 }?.toString() ?: "?") + ")",
            fontSize = 12.sp,
            color = c.muted,
        )

        if (!egg) {
            Box(modifier = Modifier.align(Alignment.CenterHorizontally)) {
                TextAction("Im Pokédex ansehen", c.accent, onPokedex)
            }
        }

        // Von Hand als tot markieren – für Tote aus der Zeit vor der App (der Grundstand hält alle für lebendig).
        // Bewusst unauffällig ganz unten, mit Rückfrage wie beim Zurücknehmen.
        if (!egg && death == null) {
            if (!s.confirmDead) {
                Box(modifier = Modifier.align(Alignment.CenterHorizontally)) {
                    TextAction("Als tot markieren", c.tint(c.muted, DeadRed, 0.5f)) { s.confirmDead = true }
                }
            } else {
                val boxShape = RoundedCornerShape(12.dp)
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(boxShape)
                        .background(c.tint(c.window, DeadRed, 0.22f))
                        .border(1.dp, c.tint(c.window, DeadRed, 0.7f), boxShape)
                        .padding(start = 12.dp, end = 4.dp, top = 6.dp, bottom = 6.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    Text(text = "Als tot markieren?", fontSize = 16.sp, fontWeight = FontWeight.Bold, color = c.text, modifier = Modifier.padding(top = 4.dp))
                    Text(
                        text = m.str("nick") + " zählt dann als gestorben (Friedhof), wie nach einem K.O. – z. B. wenn es " +
                            "schon vor der App gestorben ist. Lässt sich zurücknehmen.",
                        fontSize = 14.sp,
                        color = c.text,
                        modifier = Modifier.padding(end = 8.dp),
                    )
                    Row(modifier = Modifier.align(Alignment.End)) {
                        TextAction("Abbrechen", c.muted) { s.confirmDead = false }
                        TextAction("Als tot markieren", ReviveRed, onMarkDead)
                    }
                }
            }
        }
    }
}

@Composable
private fun Kicker(text: String) {
    Text(text = text.uppercase(), fontSize = 11.sp, fontWeight = FontWeight.Black, letterSpacing = 1.2.sp, color = HubColors.accent)
}

/** Eckdaten-Kachel (Item, Wesen …) */
@Composable
private fun Fact(label: String, value: String, modifier: Modifier = Modifier) {
    Column(
        modifier = modifier
            .clip(RoundedCornerShape(10.dp))
            .background(HubColors.surface)
            .padding(horizontal = 10.dp, vertical = 8.dp),
        verticalArrangement = Arrangement.spacedBy(1.dp),
    ) {
        Text(text = label.uppercase(), fontSize = 10.sp, fontWeight = FontWeight.Black, color = HubColors.muted)
        Text(text = value, fontSize = 13.sp, fontWeight = FontWeight.SemiBold, color = HubColors.text)
    }
}

/** Flacher Text-Knopf (wie QML Button flat) */
@Composable
private fun TextAction(text: String, color: Color, onClick: () -> Unit) {
    Box(
        modifier = Modifier
            .height(40.dp)
            .clip(RoundedCornerShape(8.dp))
            .clickable(onClick = onClick)
            .padding(horizontal = 12.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text = text, fontSize = 13.sp, fontWeight = FontWeight.SemiBold, color = color)
    }
}
