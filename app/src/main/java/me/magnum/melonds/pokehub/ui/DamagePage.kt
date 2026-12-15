package me.magnum.melonds.pokehub.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInParent
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.add
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.intOrNull
import kotlinx.serialization.json.put
import kotlinx.serialization.json.putJsonArray
import me.magnum.melonds.pokehub.PokeHubNative
import kotlin.math.roundToInt

/**
 * Eine Seite des Kampfs (Angreifer oder Verteidiger). Stufen: [stagePhys] = Ang. bzw. Vert., [stageSpec] = Sp.Ang. bzw.
 * Sp.Vert.; [stageFoeAtk] nur beim Verteidiger = sein Angriff (Schmarotzer greift damit an).
 */
private class DamageSide(val defender: Boolean) {
    val picker = MonPickerState()
    var species by mutableIntStateOf(0)
    var form by mutableIntStateOf(-1)
    var level by mutableIntStateOf(50)
    var nature by mutableIntStateOf(0)
    var ability by mutableStateOf("")
    var item by mutableStateOf("")
    var iv by mutableStateOf(List(6) { 31 })
    var ev by mutableStateOf(List(6) { 0 })
    var stagePhys by mutableIntStateOf(0)
    var stageSpec by mutableIntStateOf(0)
    var stageSpe by mutableIntStateOf(0)
    var stageFoeAtk by mutableIntStateOf(0)
    var par by mutableStateOf(false)
    var showMore by mutableStateOf(false)

    fun choose(id: Int) {
        species = id
        form = -1
        ability = ""
        item = ""
    }

    fun setIv(i: Int, v: Int) { iv = iv.toMutableList().also { it[i] = v } }
    fun setEv(i: Int, v: Int) { ev = ev.toMutableList().also { it[i] = v } }

    /** Eingabe für views::damage; [ability] = die wirksame Fähigkeit */
    fun toJson(ability: String): JsonObject = buildJsonObject {
        put("species", species); put("form", form); put("level", level); put("nature", nature)
        putJsonArray("iv") { iv.forEach { add(it) } }
        putJsonArray("ev") { ev.forEach { add(it) } }
        put(if (defender) "stageDef" else "stageAtk", stagePhys)
        put(if (defender) "stageSpD" else "stageSpA", stageSpec)
        if (defender) put("stageAtk", stageFoeAtk)
        put("stageSpe", stageSpe)
        put("ability", ability); put("item", item); put("par", par)
    }
}

/** Eingaben des Schadensrechners – bleiben erhalten, solange die Seite im Stapel liegt */
private class DamageState {
    val atk = DamageSide(defender = false)
    val def = DamageSide(defender = true)
    var move by mutableStateOf<JsonObject?>(null)     // { id, name, type, cat, power, varPower } aus moveOptions
    var power by mutableIntStateOf(0)                // eigene Stärke bei variabler Stärke
    var pickingMove by mutableStateOf(false)
    var moveQuery by mutableStateOf("")
    var defHp by mutableIntStateOf(100)
    var weather by mutableStateOf("none")
    var burn by mutableStateOf(false)
    var screens by mutableStateOf(false)
    var pinch by mutableStateOf(false)
    var shownGame: String? = null                    // Spiel, für das die Formen gewählt wurden
}

/** Fähigkeit in der Auswahl; [pinch] = Typ-Key, den sie bei wenig KP stärkt („fire“ bei Großbrand), sonst leer */
private data class AbilityOption(val value: String, val text: String, val pinch: String)

private val WEATHER = listOf(SegOption("none", "Kein Wetter"), SegOption("sun", "Sonne"), SegOption("rain", "Regen"))

/** Wirksame Fähigkeit: die gewählte, wenn das Pokémon sie hat, sonst seine erste */
private fun effectiveAbility(options: List<AbilityOption>, chosen: String): String =
    if (options.any { it.value == chosen }) chosen else options.firstOrNull()?.value ?: ""

@Composable
private fun abilityOptions(side: DamageSide): List<AbilityOption> {
    val json by rememberView("abilityOptions", buildJsonObject { put("species", side.species); put("form", side.form) })
    return remember(json) {
        (json as? JsonArray)?.mapNotNull { e ->
            (e as? JsonObject)?.let { AbilityOption(it.str("value"), it.str("text"), it.str("pinch")) }
        } ?: emptyList()
    }
}

@Composable
private fun itemOptions(side: DamageSide): List<SegOption<String>> {
    val json by rememberView("itemOptions", buildJsonObject { put("species", side.species); put("attacker", !side.defender) })
    return remember(json) {
        (json as? JsonArray)?.mapNotNull { e -> (e as? JsonObject)?.let { SegOption(it.str("value"), it.str("text")) } } ?: emptyList()
    }
}

@Composable
private fun natureOptions(): List<SegOption<Int>> {
    val json by rememberView("natureOptions")
    return remember(json) {
        (json as? JsonArray)?.mapNotNull { e -> (e as? JsonObject)?.let { SegOption(it.int("value"), it.str("text")) } } ?: emptyList()
    }
}

/**
 * PokéHub Emu: Schadensrechner (Vorlage: DamagePage.qml, dort aus Hub DamageCalc/). Formel der Generation des Spiels
 * (Gen 4 Platin, Gen 5 S2/W2) aus dem Kern (views::damage, gegen den echten Hub-Code geprüft). Welche Werte eine
 * Attacke benutzt (Schmarotzer: Angriff des Ziels, Psychoschock: Verteidigung), sagt der Kern (atkStat/defStat).
 * Aufbau: Angreifer → Attacke → Verteidiger → Kampf → Ergebnis; unten eine feste Kurzfassung, die beim Ändern der Werte
 * oben sichtbar bleibt.
 */
@Composable
fun DamagePage(entry: HubEntry) {
    val s = entry.state("damage") { DamageState() }
    val types = LocalHubTypes.current
    val scope = rememberCoroutineScope()
    val info = LocalHubInfo.current

    // Daten gewechselt (anderes Spiel oder Original ↔ ROM): Gewähltes an die neuen Daten anpassen (wie DamagePage.qml)
    LaunchedEffect(info.revision, info.gameName, info.speciesCount) {
        if (info.gameName.isEmpty() || info.speciesCount == 0)
            return@LaunchedEffect
        val otherGame = s.shownGame != null && s.shownGame != info.gameName
        s.shownGame = info.gameName
        // Arten, die es im Spiel nicht gibt (Victini → Platin), neu wählen; Form-Nummern zählt jedes Spiel anders
        for (side in listOf(s.atk, s.def)) {
            if (side.species > info.speciesCount) side.choose(0)
            else if (otherGame) side.form = -1
        }
        // Attacke mit den neuen Werten (Typ/Stärke können in der ROM anders sein); gibt es sie nicht → neu wählen
        val m = s.move ?: return@LaunchedEffect
        val fresh = withContext(Dispatchers.Default) {
            runCatching { Json.parseToJsonElement(PokeHubNative.viewJson("damageMove", "{\"id\":${m.int("id")}}")) as? JsonObject }.getOrNull()
        } ?: return@LaunchedEffect
        if (fresh.int("id") > 0) {
            s.move = fresh
        } else {
            s.move = null
            s.pickingMove = true
        }
    }

    val move = s.move
    val physical = move?.str("cat")?.let { it == "phys" } ?: true
    // Werte, die in die Rechnung gehen: atk | spa | foeAtk (Angriff des Ziels) bzw. def | spd
    val atkStat = move?.str("atkStat")?.ifEmpty { null } ?: if (physical) "atk" else "spa"
    val defStat = move?.str("defStat")?.ifEmpty { null } ?: if (physical) "def" else "spd"
    val atkAbilities = abilityOptions(s.atk)
    val defAbilities = abilityOptions(s.def)
    val atkAbility = effectiveAbility(atkAbilities, s.atk.ability)
    val defAbility = effectiveAbility(defAbilities, s.def.ability)
    val moveTypeKey = move?.let { m -> types.firstOrNull { it.id == m.int("type") }?.key } ?: ""
    val pinchPossible = atkAbilities.any { it.value == atkAbility && it.pinch.isNotEmpty() && it.pinch == moveTypeKey }

    val ready = s.atk.species > 0 && s.def.species > 0 && move != null
    val result: JsonObject? = if (ready) {
        val json by rememberView("damage", buildJsonObject {
            put("atk", s.atk.toJson(atkAbility))
            put("def", s.def.toJson(defAbility))
            put("move", move!!.int("id")); put("power", s.power)
            put("burn", s.burn); put("screens", s.screens); put("weather", s.weather)
            put("pinch", pinchPossible && s.pinch); put("hp", s.defHp)
        })
        json as? JsonObject
    } else null
    val ok = result?.bool("ok") == true

    var resultY by remember { mutableIntStateOf(0) }

    Column(modifier = Modifier.fillMaxSize()) {
        Column(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
                .verticalScroll(entry.scroll)
                .padding(HubDims.pad),
            verticalArrangement = Arrangement.spacedBy(HubDims.gap),
        ) {
            HubCard(kicker = "Angreifer") {
                SideCard(s.atk, atkStat, atkAbilities, atkAbility, result, s)
            }
            MoveCard(s)
            HubCard(kicker = "Verteidiger") {
                SideCard(s.def, defStat, defAbilities, defAbility, result, s)
            }
            HubCard(kicker = "Kampf") {
                Segmented(options = WEATHER, current = s.weather, onPick = { s.weather = it }, fill = true)
                Toggle(
                    label = "Angreifer verbrannt",
                    hint = "Physischer Schaden ×½ (nicht mit Adrenalin)",
                    checked = s.burn,
                    onToggle = { s.burn = it },
                )
                Toggle(
                    label = if (physical) "Reflektor" else "Lichtschild",
                    hint = "Schaden ×½ beim Verteidiger, außer bei Volltreffern",
                    checked = s.screens,
                    onToggle = { s.screens = it },
                )
                if (pinchPossible) {
                    Toggle(
                        label = "Angreifer hat wenig KP",
                        hint = "Unter ⅓ KP: Stärke ×1,5 durch die Fähigkeit",
                        checked = s.pinch,
                        onToggle = { s.pinch = it },
                    )
                }
            }
            if (result != null) {
                HubCard(
                    kicker = "Ergebnis",
                    modifier = Modifier.onGloballyPositioned { resultY = it.positionInParent().y.roundToInt() },
                ) {
                    if (ok) ResultDetails(result)
                    else Text(text = result.str("message"), fontSize = 14.sp, color = HubColors.muted)
                }
            }
        }

        // Feste Kurzfassung unten (sichtbar, während man oben Werte ändert)
        if (ok && result != null) {
            SummaryBar(result) { scope.launch { entry.scroll.animateScrollTo(resultY) } }
        }
    }
}

// ── Angreifer / Verteidiger ─────────────────────────────────────────────────────────────────────────────────────

/** [stat]: Wert, der von dieser Seite in die Rechnung geht – atk | spa | foeAtk (Angreifer), def | spd (Verteidiger) */
@Composable
private fun SideCard(
    side: DamageSide,
    stat: String,
    abilities: List<AbilityOption>,
    ability: String,
    result: JsonObject?,
    s: DamageState,
) {
    MonPicker(
        state = side.picker,
        speciesId = side.species,
        form = side.form,
        onChosen = side::choose,
        onFormChosen = { side.form = it },
    )
    if (side.species <= 0)
        return

    val def = side.defender
    val items = itemOptions(side)
    val natures = natureOptions()
    // Items, die es im geladenen Spiel nicht gibt (Juwel, Evolith in Platin) → „Kein Item“
    LaunchedEffect(items) {
        if (side.item.isNotEmpty() && items.isNotEmpty() && items.none { it.value == side.item })
            side.item = ""
    }
    // Schmarotzer: Stufe, IV und EV kommen vom Angriff des Ziels
    val foe = stat == "foeAtk"
    val phys = stat == "atk" || stat == "def" || foe
    // Werte-Nummern: 0 KP, 1 Ang, 2 Vert, 3 Sp.Ang, 4 Sp.Vert, 5 Init
    val statIndex = when (stat) { "def" -> 2; "spa" -> 3; "spd" -> 4; else -> 1 }
    val statName = when (stat) { "foeAtk" -> "Ziel Ang."; "atk" -> "Ang."; "spa" -> "Sp.Ang."; "def" -> "Vert."; else -> "Sp.Vert." }

    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
        StepperRow {
            Stepper(label = "Level", value = side.level, from = 1, to = 100, onEdit = { side.level = it }, modifier = Modifier.weight(1f))
            Stepper(
                label = if (foe) "Ang.-Stufe Ziel" else "$statName-Stufe",
                value = if (foe) s.def.stageFoeAtk else if (phys) side.stagePhys else side.stageSpec,
                from = -6,
                to = 6,
                signed = true,
                onEdit = { if (foe) s.def.stageFoeAtk = it else if (phys) side.stagePhys = it else side.stageSpec = it },
                modifier = Modifier.weight(1f),
            )
        }
        if (def) {
            Column {
                Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                    FieldLabel("KP jetzt", Modifier.weight(1f))
                    val ok = result?.bool("ok") == true
                    Text(
                        text = "${s.defHp} %" + if (ok) "  ·  ${result.int("hpCur")}/${result.int("hp")} KP" else "",
                        fontSize = 14.sp,
                        fontWeight = FontWeight.Black,
                        color = hpColor(s.defHp),
                    )
                }
                HpSlider(value = s.defHp, onChange = { s.defHp = it })
            }
        }
        Picker(
            options = abilities.map { SegOption(it.value, it.text) },
            current = ability,
            onPick = { side.ability = it },
            label = "Fähigkeit",
        )
        Picker(options = items, current = side.item, onPick = { side.item = it }, label = "Item")
        MoreButton(text = "Wesen, IV/EV, Initiative", open = side.showMore, onClick = { side.showMore = !side.showMore })
        if (side.showMore) {
            Picker(options = natures, current = side.nature, onPick = { side.nature = it }, label = "Wesen")
            if (def) IvEvRow(side, 0, "KP")
            IvEvRow(if (foe) s.def else side, statIndex, statName)
            IvEvRow(side, 5, "Init.")
            StepperRow {
                Stepper(
                    label = "Init.-Stufe",
                    value = side.stageSpe,
                    from = -6,
                    to = 6,
                    signed = true,
                    onEdit = { side.stageSpe = it },
                    modifier = Modifier.weight(1f),
                )
                EmptyCell()
            }
            Toggle(
                label = "Paralysiert",
                hint = if (def) "Initiative ×¼" else "Initiative ×¼ (Adrenalin: Angriff ×1,5)",
                checked = side.par,
                onToggle = { side.par = it },
            )
        }
    }
}

/** IV (0–31) und EV (0–252, Viererschritte) eines Werts nebeneinander */
@Composable
private fun IvEvRow(side: DamageSide, stat: Int, name: String) {
    StepperRow {
        Stepper(label = "$name IV", value = side.iv[stat], from = 0, to = 31, onEdit = { side.setIv(stat, it) }, modifier = Modifier.weight(1f))
        Stepper(label = "$name EV", value = side.ev[stat], from = 0, to = 252, step = 4, onEdit = { side.setEv(stat, it) }, modifier = Modifier.weight(1f))
    }
}

// ── Attacke ─────────────────────────────────────────────────────────────────────────────────────────────────────

@Composable
private fun MoveCard(s: DamageState) {
    val focusManager = LocalFocusManager.current
    val move = s.move
    val picking = s.pickingMove || move == null

    fun stopPicking() {
        s.pickingMove = false
        s.moveQuery = ""
        focusManager.clearFocus()
    }

    HubCard(kicker = "Attacke") {
        if (!picking && move != null) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                TypeIcon(move.int("type"), 34.dp)
                Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                    Text(
                        text = move.str("name"),
                        fontSize = 17.sp,
                        fontWeight = FontWeight.Black,
                        color = HubColors.text,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    Text(
                        text = (if (move.bool("varPower")) "Stärke variabel" else "Stärke " + move.int("power")) +
                            " · " + (if (move.str("cat") == "phys") "Physisch" else "Speziell"),
                        fontSize = 12.sp,
                        color = HubColors.muted,
                    )
                }
                SmallButton(text = "Ändern", onClick = { s.pickingMove = true })
            }
            if (move.bool("varPower")) {
                Stepper(
                    label = "Stärke (variabel – selbst eintragen)",
                    value = s.power,
                    from = 0,
                    to = 250,
                    step = 5,
                    onEdit = { s.power = it },
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        }

        if (picking) {
            SearchBox(
                value = s.moveQuery,
                onValueChange = { s.moveQuery = it },
                placeholder = if (s.atk.species > 0) "Attacke suchen (lernbare zuerst)" else "Attacke suchen",
                actionText = if (move != null) "Abbrechen" else "",
                onAction = ::stopPicking,
                autoFocus = move != null,
            )
            if (s.moveQuery.isEmpty() && s.atk.species == 0) {
                Text(
                    text = "Erst den Angreifer wählen – dann stehen hier seine Attacken. Oder direkt suchen.",
                    fontSize = 12.sp,
                    color = HubColors.muted,
                )
            }
            val listJson by rememberView("moveOptions", buildJsonObject {
                put("species", s.atk.species); put("form", s.atk.form); put("query", s.moveQuery)
            })
            val moves = remember(listJson) { (listJson as? JsonArray)?.take(40)?.mapNotNull { it as? JsonObject } ?: emptyList() }
            Column {
                moves.forEach { m ->
                    MoveRow(m, searching = s.moveQuery.isNotEmpty()) {
                        s.move = m
                        s.power = 0
                        stopPicking()
                    }
                }
            }
        }
    }
}

/** Eine Attacke in der Auswahl: Typ, Name (nicht lernbar = grau, nur beim Suchen), Stärke, Klasse */
@Composable
private fun MoveRow(m: JsonObject, searching: Boolean, onClick: () -> Unit) {
    val cat = moveCat(m.str("cat"))
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .height(44.dp)
            .clip(RoundedCornerShape(10.dp))
            .clickable(onClick = onClick)
            .padding(horizontal = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        TypeIcon(m.int("type"), 24.dp)
        Text(
            text = m.str("name"),
            fontSize = 14.sp,
            fontWeight = FontWeight.Bold,
            color = if (m.bool("learn") || !searching) HubColors.text else HubColors.muted,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.weight(1f),
        )
        Text(
            text = if (m.bool("varPower")) "var." else m.int("power").toString(),
            fontSize = 13.sp,
            fontWeight = FontWeight.Bold,
            color = HubColors.muted,
        )
        Text(
            text = cat.text.uppercase(),
            fontSize = 10.sp,
            fontWeight = FontWeight.Black,
            color = cat.fg,
            textAlign = TextAlign.Center,
            modifier = Modifier
                .width(46.dp)
                .clip(RoundedCornerShape(6.dp))
                .background(cat.bg)
                .padding(vertical = 3.dp),
        )
    }
}

// ── Ergebnis ────────────────────────────────────────────────────────────────────────────────────────────────────

private fun koColor(hits: Int): Color = when (hits) {
    1 -> Color(0xFFFF5555)
    2 -> Color(0xFFFF9944)
    else -> HubColors.accent
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun ResultDetails(r: JsonObject) {
    val hp = r.int("hp")
    val hpCur = r.int("hpCur")
    val ko = r.obj("ko")
    val koCrit = r.obj("koCrit")

    Column {
        Text(
            text = r.str("minPct") + " – " + r.str("maxPct") + " %",
            fontSize = 30.sp,
            fontWeight = FontWeight.Black,
            color = HubColors.text,
        )
        Text(
            text = "${r.int("min")}–${r.int("max")} Schaden von $hp KP" + if (hpCur < hp) " (jetzt $hpCur)" else "",
            fontSize = 13.sp,
            color = HubColors.muted,
        )
    }
    HpBar(r.dbl("barCur"), r.dbl("barMin"), r.dbl("barMax"))
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        Text(text = ko.str("title"), fontSize = 18.sp, fontWeight = FontWeight.Black, color = koColor(ko.int("hits")))
        Text(text = ko.str("sub"), fontSize = 13.sp, color = HubColors.muted, modifier = Modifier.weight(1f))
    }
    Text(
        text = "Rest-KP nach dem Treffer: ${r.int("leftMin")}–${r.int("leftMax")}",
        fontSize = 12.sp,
        color = HubColors.muted,
    )
    Box(Modifier.fillMaxWidth().height(1.dp).background(HubColors.line))
    Text(
        text = "Volltreffer: " + r.str("critMinPct") + " – " + r.str("critMaxPct") + " %  ·  " + koCrit.str("title") +
            koCrit.str("sub").let { if (it.isNotEmpty()) " ($it)" else "" },
        fontSize = 13.sp,
        color = HubColors.text,
    )
    val notes = buildList {
        add(r.str("effText") + if (r.bool("stab")) " · mit STAB" else "")
        r.str("moveNote").let { if (it.isNotEmpty()) add(it) }
        r.str("immuneBy").let { if (it.isNotEmpty()) add("Immun durch $it") }
        r.str("firstOnly").let { if (it.isNotEmpty()) add(it) }
        if (((r["fixed"] as? JsonPrimitive)?.intOrNull ?: -1) >= 0) add("Fester Schaden")
        add(r.str("speed"))
    }
    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        notes.forEach { note ->
            Text(
                text = note,
                fontSize = 12.sp,
                color = HubColors.text,
                modifier = Modifier
                    .clip(RoundedCornerShape(12.dp))
                    .background(HubColors.surface)
                    .padding(horizontal = 10.dp, vertical = 5.dp),
            )
        }
    }
    val rolls = r.ints("rolls").joinToString(", ")
    Text(text = r.str("speedValues") + "  ·  Würfe: " + rolls, fontSize = 11.sp, color = HubColors.muted)
}

/** KP-Balken: Rest nach dem Treffer (grün), Schadensbereich (orange), sicher verloren (rötlich, deckend) */
@Composable
private fun HpBar(cur: Double, min: Double, max: Double) {
    val lost = HubColors.tint(HubColors.window, Color(0xFFF05050), 0.35f)
    Canvas(modifier = Modifier.fillMaxWidth().height(14.dp)) {
        val w = size.width
        val h = size.height
        val radius = CornerRadius(h / 2, h / 2)
        drawRoundRect(color = lost, cornerRadius = radius)
        val green = (w * maxOf(0.0, cur - max)).toFloat()
        if (green > 0f)
            drawRoundRect(color = Color(0xFF50E880), size = Size(green, h), cornerRadius = radius)
        val orange = (w * (minOf(cur, max) - minOf(cur, min))).toFloat()
        if (orange > 0f)
            drawRect(color = Color(0xFFF09040), topLeft = Offset(green, 0f), size = Size(orange, h))
    }
}

@Composable
private fun SummaryBar(r: JsonObject, onDetails: () -> Unit) {
    val ko = r.obj("ko")
    Column(modifier = Modifier.fillMaxWidth().background(HubColors.window)) {
        Box(Modifier.fillMaxWidth().height(1.dp).background(HubColors.line))
        Row(
            modifier = Modifier.fillMaxWidth().height(53.dp).padding(horizontal = HubDims.pad),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            Text(
                text = r.str("minPct") + " – " + r.str("maxPct") + " %",
                fontSize = 18.sp,
                fontWeight = FontWeight.Black,
                color = HubColors.text,
            )
            Text(
                text = ko.str("title") + ko.str("sub").let { if (it.isNotEmpty()) " · $it" else "" },
                fontSize = 13.sp,
                color = HubColors.muted,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f),
            )
            SmallButton(text = "Details", onClick = onDetails)
        }
    }
}
