package me.magnum.melonds.pokehub.ui

import androidx.compose.animation.animateContentSize
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.DropdownMenu
import androidx.compose.material.DropdownMenuItem
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshots.SnapshotStateList
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put

/** Auswahl auf der Pokémon-Seite – bleibt erhalten, solange die Seite im Stapel liegt */
private class PokemonState {
    var form by mutableIntStateOf(-1)
    var moveTab by mutableStateOf("level")
    var female by mutableStateOf(false)          // weibliches Sprite (nur bei Pokémon mit Geschlechtsunterschied)
    val openMoves: SnapshotStateList<String> = mutableStateListOf()   // aufgeklappte Attacken („level:84“)
    var shownGame: String? = null                // Spiel, für das die Form gewählt wurde
}

/** Pokémon-Seite mit vorgewählter Form ([form] = Index wie im Kern, -1 Grundform) und ♀-Sprite öffnen (Team-Details) */
fun PokeHubController.openPokemon(id: Int, form: Int = -1, female: Boolean = false) {
    val entry = HubEntry(HubPage.POKEMON, id)
    entry.state("pokemon") { PokemonState().also { it.form = form; it.female = female } }
    push(entry)
}

private val MOVE_TABS = listOf("level" to "Level", "tm" to "TM/VM", "tutor" to "Tutor", "egg" to "Ei")

/** Wertebalken wie im Hub (PokemonInfo statBarColor) */
private fun statColor(v: Int) = Color(
    when {
        v < 50 -> 0xFFF87171
        v < 80 -> 0xFFFBBF24
        v < 100 -> 0xFFA3E635
        else -> 0xFF34D399
    }
)

/** Attacken-Klasse wie im Hub (.move-cat-*): Hintergrund (deckend gemischt), Schrift, Text */
data class MoveCat(val bg: Color, val fg: Color, val text: String)

fun moveCat(cat: String) = when (cat) {
    "phys" -> MoveCat(HubColors.tint(HubColors.window, Color(0xFFC03028), 0.35f), Color(0xFFF87171), "Phys.")
    "spec" -> MoveCat(HubColors.tint(HubColors.window, Color(0xFF6050A0), 0.45f), Color(0xFFA78BFA), "Spez.")
    else -> MoveCat(HubColors.tint(HubColors.window, Color(0xFF488488), 0.40f), Color(0xFF6DD8D8), "Status")
}

/**
 * PokéHub Emu: Pokémon-Seite (Vorlage: PokemonPage.qml, dort aus Hub PokemonInfo/). Alle Daten (Original oder aus der
 * ROM) kommen fertig aus dem Kern (views::speciesDetail). Reihenfolge wie im Hub: Steckbrief, Basiswerte, Typ-Wirkung,
 * Fähigkeiten, Entwicklung, Attacken, Fundorte, Details. [entry].arg = Nationaldex-Nr.
 */
@Composable
fun PokemonPage(entry: HubEntry, onOpenSpecies: (Int) -> Unit) {
    val s = entry.state("pokemon") { PokemonState() }
    val speciesId = entry.arg
    val hub = LocalHubInfo.current
    val controller = LocalHubController.current

    // Daten gewechselt: Art gibt es im geladenen Spiel nicht (Victini → Platin) → Seite (und alles darüber) schließen;
    // anderes Spiel → Grundform (Form-Nummern zählt jedes Spiel anders, Arceus: Platin hat „???“ mittendrin)
    LaunchedEffect(hub.revision, hub.gameName, hub.speciesCount) {
        if (hub.gameName.isEmpty() || hub.speciesCount == 0)
            return@LaunchedEffect
        if (speciesId > hub.speciesCount) {
            val stack = controller?.stack ?: return@LaunchedEffect
            val i = stack.indexOf(entry)
            if (i > 0)
                while (stack.size > i) stack.removeAt(stack.lastIndex)
            return@LaunchedEffect
        }
        if (s.shownGame != null && s.shownGame != hub.gameName)
            s.form = -1
        s.shownGame = hub.gameName
    }

    val infoJson by rememberView("speciesDetail", buildJsonObject { put("id", speciesId); put("form", s.form) })
    // Bis die Seite zu ist, den letzten gültigen Stand zeigen (sonst liefe alles auf ein leeres Objekt)
    val fresh = (infoJson as? JsonObject)?.takeIf { it.containsKey("name") }
    val last = remember { arrayOfNulls<JsonObject>(1) }
    if (fresh != null)
        last[0] = fresh
    val info = fresh ?: last[0] ?: return
    val name = info.str("name")

    LaunchedEffect(name) { entry.title = name }

    Column(
        modifier = Modifier
            .verticalScroll(entry.scroll)
            .padding(HubDims.pad),
        verticalArrangement = Arrangement.spacedBy(HubDims.gap),
    ) {
        ProfileCard(info, speciesId, s)
        StatsCard(info)
        HubCard(kicker = "Typ-Wirkung", sub = "Wie Attacken jedes Typs auf $name wirken") {
            val d = info.obj("defense")
            EffectRow(4.0, "Doppelt schwach", d.ints("x4"))
            EffectRow(2.0, "Schwach", d.ints("x2"))
            EffectRow(0.5, "Resistent", d.ints("x05"))
            EffectRow(0.25, "Doppelt resistent", d.ints("x025"))
            EffectRow(0.0, "Immun", d.ints("x0"))
        }
        AbilitiesCard(info)
        EvolutionCard(info, speciesId, onOpenSpecies)
        MovesCard(info, s)
        EncountersCard(info)
        HubCard(kicker = "Details") {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                DetailRow("Wachstum", info.str("growth"))
                DetailRow("Ei-Gruppen", info.str("eggGroups"))
                DetailRow("Schlüpfen", info.str("hatch"))
                DetailRow("Basis-EP", info.num("baseExp"))
                DetailRow("EV-Ertrag", info.str("evYield"))
                DetailRow("Freundschaft", info.num("friendship"))
                DetailRow("Trägt (wild)", info.str("heldItems").ifEmpty { "—" })
            }
        }
    }
}

/** Zahl als Text, fehlt sie → leer */
private fun JsonObject?.num(key: String): String = if (this?.containsKey(key) == true) int(key).toString() else ""

// ── Steckbrief ──────────────────────────────────────────────────────────────────────────────────────────────────

@Composable
private fun ProfileCard(info: JsonObject, speciesId: Int, s: PokemonState) {
    val types = LocalHubTypes.current
    val hasFemale = info.bool("hasFemale")
    val forms = info.arr("forms")?.mapNotNull { (it as? JsonObject)?.let { f -> SegOption(f.int("index"), f.str("name")) } } ?: emptyList()

    HubCard {
        // Nur das Sprite, groß und mittig (Nico: kein Kreis, kein Schein). Oben rechts ♂/♀, wenn das Weibchen anders
        // aussieht (Gen 4: 93 Pokémon, z. B. Hippopotas)
        Box(modifier = Modifier.fillMaxWidth().height(160.dp)) {
            PixelSprite(
                url = spriteUrl(info.str("sprite"), s.female && hasFemale),
                box = 160.dp,
                modifier = Modifier.align(Alignment.TopCenter),
            )
            if (hasFemale) {
                Segmented(
                    options = listOf(SegOption(false, "♂"), SegOption(true, "♀")),
                    current = s.female,
                    onPick = { s.female = it },
                    height = 32.dp,
                    partMinWidth = 36.dp,
                    modifier = Modifier.align(Alignment.TopEnd),
                )
            }
        }
        Column(modifier = Modifier.fillMaxWidth().padding(top = 2.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Text(
                text = info.str("name"),
                fontSize = 26.sp,
                fontWeight = FontWeight.Black,
                color = HubColors.text,
                textAlign = TextAlign.Center,
                modifier = Modifier.fillMaxWidth(),
            )
            val category = info.str("category")
            Text(
                text = "#" + speciesId.toString().padStart(3, '0') + if (category.isNotEmpty()) "  ·  $category" else "",
                fontSize = 13.sp,
                color = HubColors.muted,
                textAlign = TextAlign.Center,
                modifier = Modifier.fillMaxWidth(),
            )
        }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterHorizontally),
        ) {
            info.ints("types").forEach { t -> TypeChip(typeId = t, text = types.nameOf(t)) }
        }

        // Formen (Giratina, Shaymin …): bis 3 als Umschalter aus einem Stück, mehr (Rotom, Deoxys) als Auswahlliste –
        // beides mittig
        if (forms.isNotEmpty()) {
            Box(modifier = Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                if (forms.size <= 3)
                    Segmented(options = forms, current = s.form, onPick = { s.form = it })
                else
                    FormPicker(forms, s.form) { s.form = it }
            }
        }
        val formNote = info.str("formNote")
        if (formNote.isNotEmpty()) {
            Text(
                text = formNote,
                fontSize = 12.sp,
                color = HubColors.muted,
                textAlign = TextAlign.Center,
                modifier = Modifier.fillMaxWidth(),
            )
        }

        // Kurzinfos
        Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Fact("Größe", info.str("height"))
                Fact("Gewicht", info.str("weight"))
                Fact("Fangrate", info.num("catchRate"))
            }
            Row { Fact("Geschlecht", info.str("gender")) }
        }
    }
}

/** Auswahlliste für viele Formen (Rotom, Deoxys …): gleiche Optik wie der Umschalter, Liste klappt darunter auf */
@Composable
private fun FormPicker(forms: List<SegOption<Int>>, current: Int, onPick: (Int) -> Unit) {
    var open by remember { mutableStateOf(false) }
    val pill = RoundedCornerShape(50)
    Box {
        Box(
            modifier = Modifier
                .width(220.dp)
                .height(38.dp)
                .clip(pill)
                .background(if (open) HubColors.surfaceHover else HubColors.surface)
                .border(1.dp, if (open) HubColors.accent else HubColors.line, pill)
                .clickable { open = true },
            contentAlignment = Alignment.Center,
        ) {
            Text(
                text = forms.firstOrNull { it.value == current }?.text ?: forms.first().text,
                fontSize = 13.sp,
                fontWeight = FontWeight.Bold,
                color = HubColors.text,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.padding(start = 18.dp, end = 34.dp),
            )
            Text(
                text = "▾",
                fontSize = 14.sp,
                color = HubColors.muted,
                modifier = Modifier.align(Alignment.CenterEnd).padding(end = 16.dp),
            )
        }
        DropdownMenu(
            expanded = open,
            onDismissRequest = { open = false },
            modifier = Modifier.width(220.dp).background(HubColors.window),
        ) {
            forms.forEach { f ->
                DropdownMenuItem(onClick = { onPick(f.value); open = false }) {
                    Text(
                        text = f.text,
                        fontSize = 14.sp,
                        fontWeight = if (f.value == current) FontWeight.Bold else FontWeight.Normal,
                        color = if (f.value == current) HubColors.accent else HubColors.text,
                    )
                }
            }
        }
    }
}

/** Kurzinfo-Kachel (Größe, Gewicht …) */
@Composable
private fun RowScope.Fact(label: String, value: String) {
    val shape = RoundedCornerShape(12.dp)
    Column(
        modifier = Modifier
            .weight(1f)
            .height(52.dp)
            .clip(shape)
            .background(HubColors.surface)
            .border(1.dp, HubColors.line, shape),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(2.dp, Alignment.CenterVertically),
    ) {
        Text(
            text = label.uppercase(),
            fontSize = 10.sp,
            fontWeight = FontWeight.Bold,
            letterSpacing = 0.6.sp,
            color = HubColors.muted,
        )
        Text(
            text = value,
            fontSize = 14.sp,
            fontWeight = FontWeight.Black,
            color = HubColors.text,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.padding(horizontal = 6.dp),
        )
    }
}

// ── Basiswerte ──────────────────────────────────────────────────────────────────────────────────────────────────

@Composable
private fun StatsCard(info: JsonObject) {
    HubCard(kicker = "Basiswerte") {
        info.arr("stats")?.forEach { e ->
            val stat = e as? JsonObject ?: return@forEach
            val value = stat.int("value")
            val fraction by animateFloatAsState((value / 255f).coerceIn(0f, 1f), tween(400), label = "stat")
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Text(
                    text = stat.str("label"),
                    fontSize = 12.sp,
                    fontWeight = FontWeight.Bold,
                    color = HubColors.muted,
                    textAlign = TextAlign.End,
                    modifier = Modifier.width(92.dp),
                )
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .height(8.dp)
                        .clip(RoundedCornerShape(4.dp))
                        .background(HubColors.surface)
                ) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth(fraction)
                            .fillMaxHeight()
                            .clip(RoundedCornerShape(4.dp))
                            .background(statColor(value))
                    )
                }
                Text(
                    text = value.toString(),
                    fontSize = 13.sp,
                    fontWeight = FontWeight.Black,
                    color = HubColors.text,
                    textAlign = TextAlign.End,
                    modifier = Modifier.width(32.dp),
                )
            }
        }
        Box(modifier = Modifier.fillMaxWidth().height(1.dp).background(HubColors.line))
        Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text(
                text = "GESAMT",
                fontSize = 11.sp,
                fontWeight = FontWeight.Bold,
                letterSpacing = 0.8.sp,
                color = HubColors.muted,
                modifier = Modifier.weight(1f),
            )
            Text(text = info.num("total"), fontSize = 18.sp, fontWeight = FontWeight.Black, color = HubColors.accent)
        }
    }
}

// ── Fähigkeiten ─────────────────────────────────────────────────────────────────────────────────────────────────

@Composable
private fun AbilitiesCard(info: JsonObject) {
    HubCard(kicker = "Fähigkeiten") {
        info.arr("abilities")?.forEach { e ->
            val a = e as? JsonObject ?: return@forEach
            val shape = RoundedCornerShape(12.dp)
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(shape)
                    .background(HubColors.surface)
                    .border(1.dp, HubColors.line, shape)
                    .padding(horizontal = 14.dp, vertical = 12.dp),
                verticalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                Text(text = a.str("name"), fontSize = 15.sp, fontWeight = FontWeight.Black, color = HubColors.text)
                Text(text = a.str("desc"), fontSize = 13.sp, lineHeight = 16.sp, color = HubColors.muted)
            }
        }
    }
}

// ── Entwicklung ─────────────────────────────────────────────────────────────────────────────────────────────────

/** Eine Entwicklungsstufe aus dem Kern: Bedingung davor („Lv. 16“, leer bei der ersten), Nr., Name */
private data class EvoStep(val cond: String, val id: Int, val name: String)

/** Gemeinsame Anfangsstufen einmal, darunter eingerückt die Zweige (z. B. Evoli) */
@Composable
private fun EvolutionCard(info: JsonObject, speciesId: Int, onOpenSpecies: (Int) -> Unit) {
    val paths = info.arr("evolutions")?.map { p ->
        (p as? JsonArray)?.mapNotNull { (it as? JsonObject)?.let { o -> EvoStep(o.str("cond"), o.int("id"), o.str("name")) } } ?: emptyList()
    } ?: emptyList()
    val none = paths.size == 1 && paths[0].size == 1
    val shared = if (paths.size <= 1) {
        paths.firstOrNull()?.size ?: 0
    } else {
        var k = 0
        while (paths.all { it.size > k && it[k].id == paths[0][k].id }) k++
        k
    }
    val open = { id: Int -> if (id != speciesId) onOpenSpecies(id) }

    HubCard(kicker = "Entwicklung") {
        if (none || paths.isEmpty()) {
            Text(text = "Entwickelt sich nicht.", fontSize = 13.sp, fontStyle = FontStyle.Italic, color = HubColors.muted)
        } else {
            EvoRow(paths[0].take(shared), speciesId, onClick = open)
            if (paths.size > 1) {
                paths.forEach { path ->
                    EvoRow(path.drop(shared), speciesId, arrowWidth = 112.dp, onClick = open, modifier = Modifier.padding(start = 28.dp))
                }
            }
        }
    }
}

/** Eine Reihe Entwicklungsstufen; vor jeder Stufe mit Bedingung ein Pfeil samt Bedingung */
@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun EvoRow(steps: List<EvoStep>, speciesId: Int, onClick: (Int) -> Unit, modifier: Modifier = Modifier, arrowWidth: Dp = 0.dp) {
    FlowRow(
        modifier = modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(4.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        steps.forEach { step ->
            Row(horizontalArrangement = Arrangement.spacedBy(4.dp), verticalAlignment = Alignment.CenterVertically) {
                if (step.cond.isNotEmpty()) {
                    Column(
                        // feste Breite bei Zweigen (stehen bündig untereinander), sonst so breit wie die Bedingung
                        modifier = if (arrowWidth > 0.dp) Modifier.width(arrowWidth) else Modifier.widthIn(min = 44.dp, max = 110.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                    ) {
                        Text(text = "→", fontSize = 16.sp, color = HubColors.muted)
                        Text(
                            text = step.cond,
                            fontSize = 10.sp,
                            lineHeight = 13.sp,
                            fontWeight = FontWeight.Bold,
                            color = HubColors.accent,
                            textAlign = TextAlign.Center,
                            modifier = Modifier.padding(horizontal = 2.dp),
                        )
                    }
                }
                EvoStage(step, current = step.id == speciesId) { onClick(step.id) }
            }
        }
    }
}

@Composable
private fun EvoStage(step: EvoStep, current: Boolean, onClick: () -> Unit) {
    val shape = RoundedCornerShape(14.dp)
    Column(
        modifier = Modifier
            .size(76.dp, 92.dp)
            .clip(shape)
            .background(HubColors.surface)
            .border(1.dp, if (current) HubColors.accent else HubColors.line, shape)
            .clickable(onClick = onClick),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        PixelSprite(url = spriteUrl(step.id.toString()), box = 64.dp)
        Text(
            text = step.name,
            fontSize = 11.sp,
            fontWeight = FontWeight.Bold,
            color = HubColors.text,
            textAlign = TextAlign.Center,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.padding(horizontal = 4.dp),
        )
    }
}

// ── Attacken ────────────────────────────────────────────────────────────────────────────────────────────────────

@Composable
private fun MovesCard(info: JsonObject, s: PokemonState) {
    val moves = info.obj("moves")
    val current = moves.arr(s.moveTab)?.mapNotNull { it as? JsonObject } ?: emptyList()

    HubCard(kicker = "Attacken") {
        Segmented(
            options = MOVE_TABS.map { (key, label) -> SegOption(key, "$label ${moves.arr(key)?.size ?: 0}") },
            current = s.moveTab,
            onPick = { s.moveTab = it },
            fill = true,
            modifier = Modifier.fillMaxWidth(),
        )
        if (current.isEmpty())
            Text(text = "Keine.", fontSize = 13.sp, fontStyle = FontStyle.Italic, color = HubColors.muted)
        current.forEach { move ->
            // Antippen klappt die Beschreibung auf (nur Android – am Handy gibt es kein Darüberfahren)
            val key = s.moveTab + ":" + move.int("id")
            MoveRow(move, expanded = key in s.openMoves) {
                if (!s.openMoves.remove(key)) s.openMoves.add(key)
            }
        }
    }
}

/** Eine Attacke: Level/TM, Name, Werte, Typ, Klasse; aufgeklappt mit Beschreibung */
@Composable
private fun MoveRow(move: JsonObject, expanded: Boolean, onClick: () -> Unit) {
    val cat = moveCat(move.str("cat"))
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(8.dp))
            .clickable(onClick = onClick)
            .animateContentSize(tween(150)),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            Text(
                text = move.str("tag"),
                fontSize = 12.sp,
                fontWeight = FontWeight.Black,
                color = HubColors.accent,
                maxLines = 1,
                modifier = Modifier.width(40.dp),
            )
            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(1.dp)) {
                Text(
                    text = move.str("name"),
                    fontSize = 14.sp,
                    fontWeight = FontWeight.Bold,
                    color = HubColors.text,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                Text(
                    text = "Stärke ${move.str("power")} · Gen. ${move.str("acc")} · AP ${move.int("pp")}",
                    fontSize = 11.sp,
                    color = HubColors.muted,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            TypeIcon(move.int("type"), 22.dp)
            Text(
                text = cat.text.uppercase(),
                fontSize = 10.sp,
                fontWeight = FontWeight.Black,
                color = cat.fg,
                textAlign = TextAlign.Center,
                maxLines = 1,
                modifier = Modifier
                    .width(46.dp)
                    .clip(RoundedCornerShape(6.dp))
                    .background(cat.bg)
                    .padding(vertical = 3.dp),
            )
        }
        val desc = move.str("desc")
        if (expanded && desc.isNotEmpty()) {
            Text(
                text = desc,
                fontSize = 12.sp,
                lineHeight = 16.sp,
                color = HubColors.muted,
                modifier = Modifier.padding(start = 50.dp, top = 4.dp, bottom = 4.dp),
            )
        }
    }
}

// ── Fundorte ────────────────────────────────────────────────────────────────────────────────────────────────────

@Composable
private fun EncountersCard(info: JsonObject) {
    val hub = LocalHubInfo.current
    val encounters = info.arr("encounters")?.mapNotNull { it as? JsonObject } ?: emptyList()
    HubCard(
        kicker = if (hub.gameName.isNotEmpty()) "Fundorte in ${hub.gameName}" else "Fundorte",
        sub = if (encounters.isEmpty())
            "Nicht wild anzutreffen – z. B. Starter, Geschenk, Entwicklung, Ei oder besondere Begegnung."
        else
            "Wilde Pokémon" + if (hub.dataLabel.isNotEmpty()) " (${hub.dataLabel})" else "",
    ) {
        encounters.forEach { enc ->
            Column(modifier = Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                val area = enc.str("area")
                Text(
                    text = enc.str("location") + if (area.isNotEmpty()) " · $area" else "",
                    fontSize = 14.sp,
                    fontWeight = FontWeight.Bold,
                    color = HubColors.text,
                )
                enc.arr("rows")?.forEach { r ->
                    val row = r as? JsonObject ?: return@forEach
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Text(
                            text = row.str("label"),
                            fontSize = 12.sp,
                            fontWeight = FontWeight.Bold,
                            color = HubColors.accent,
                            modifier = Modifier.width(78.dp),
                        )
                        Text(text = row.str("detail"), fontSize = 12.sp, color = HubColors.muted, modifier = Modifier.weight(1f))
                        Text(text = row.str("levels"), fontSize = 12.sp, fontWeight = FontWeight.Bold, color = HubColors.text)
                    }
                }
            }
        }
    }
}

// ── Details ─────────────────────────────────────────────────────────────────────────────────────────────────────

@Composable
private fun DetailRow(label: String, value: String) {
    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
        Text(
            text = label,
            fontSize = 12.sp,
            fontWeight = FontWeight.Bold,
            color = HubColors.muted,
            modifier = Modifier.width(96.dp),
        )
        Text(text = value, fontSize = 13.sp, color = HubColors.text, modifier = Modifier.weight(1f))
    }
}
