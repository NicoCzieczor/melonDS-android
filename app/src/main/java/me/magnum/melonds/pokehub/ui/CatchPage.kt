package me.magnum.melonds.pokehub.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import java.math.BigDecimal
import java.math.RoundingMode
import kotlin.math.roundToInt

/** Eingaben der Fangrate-Seite – bleiben erhalten, solange die Seite im Stapel liegt */
private class CatchState {
    val picker = MonPickerState()
    var speciesId by mutableIntStateOf(0)
    var hp by mutableIntStateOf(100)
    var falseSwipe by mutableStateOf(false)
    var status by mutableStateOf("none")      // none, sleep (Schlaf/Eis), other (Paralyse/Gift/Brand)
    var level by mutableIntStateOf(20)
    var turn by mutableIntStateOf(1)
    /** Besondere Lagen (Schlüssel aus dem Kern: firstTurn, dark, diving, caught, Gen 5 darkGrass) */
    val flags = mutableStateMapOf<String, Boolean>()
    var dexCaught by mutableIntStateOf(0)     // Gen 5: gefangene Arten (Untergrenze der gewählten Stufe)
    var showSpecial by mutableStateOf(false)
}

/** Ein Ball aus der Kern-Ansicht „catchChances“ */
private data class BallChance(val key: String, val name: String, val note: String, val probability: Double, val throws: Int)

private val STATUS = listOf(SegOption("none", "Keiner"), SegOption("sleep", "Schlaf · Eis"), SegOption("other", "Para · Gift · Brand"))

private fun pct(p: Double): String = when {
    p >= 1 -> "100 %"
    p < 0.001 -> "< 0,1 %"
    // wie JS toFixed(1) in der Windows-Seite: auf dem exakten Binärwert runden
    else -> BigDecimal(p * 100).setScale(1, RoundingMode.HALF_UP).toPlainString().replace('.', ',') + " %"
}

private fun throwsText(p: Double, n: Int): String = when {
    p >= 1 -> "sicher"
    n < 0 -> "unmöglich"
    n == 1 -> "1 Wurf für 90 %"
    else -> "$n Würfe für 90 %"
}

/**
 * PokéHub Emu: Fangrate (Vorlage: CatchPage.qml, dort aus Hub Catchrate/). Formel der Generation des Spiels exakt wie
 * im Spiel (Gen 4 Platin, Gen 5 S2/W2 mit dunklem Gras und Kritischem Fang), gerechnet im Kern (views::catchChances).
 * Die Schalter für besondere Lagen und die Auswahl „gefangene Arten“ kommen aus dem Kern. Oben Pokémon, darunter die
 * Kampflage, unten alle Bälle nach Chance.
 */
@Composable
fun CatchPage(entry: HubEntry) {
    val s = entry.state("catch") { CatchState() }
    val info = LocalHubInfo.current

    // Anderes Spiel geladen, das die Art nicht hat (Victini gewählt, dann Platin) → neu wählen
    LaunchedEffect(info.revision, info.speciesCount) {
        if (info.speciesCount > 0 && s.speciesId > info.speciesCount)
            s.speciesId = 0
    }
    val hasMon = s.speciesId > 0 && (info.speciesCount == 0 || s.speciesId <= info.speciesCount)

    // Schalter und Stufen hängen nur am Spiel – eigene Abfrage, damit sie beim Umschalten nicht neu entstehen
    val rulesJson by rememberView("catchChances", buildJsonObject { put("species", if (hasMon) s.speciesId else 0) })
    val rules = (rulesJson as? JsonObject)?.takeIf { hasMon && it.containsKey("balls") }
    val conditions = rules.arr("conditions").objects()
    val dexSteps = rules.arr("dexSteps").objects().map { SegOption(it.int("value"), it.str("text")) }

    val resultJson by rememberView("catchChances", buildJsonObject {
        put("species", if (hasMon) s.speciesId else 0); put("level", s.level); put("hp", s.hp); put("falseSwipe", s.falseSwipe)
        put("status", s.status); put("turn", s.turn); put("dexCaught", s.dexCaught)
        s.flags.forEach { (key, on) -> put(key, on) }
    })
    val result = (resultJson as? JsonObject)?.takeIf { hasMon && it.containsKey("balls") }
    // nach Chance sortiert, bei Gleichstand in Spiel-Reihenfolge (sortedByDescending ist stabil)
    val balls = remember(result) {
        (result?.get("balls") as? JsonArray)?.mapNotNull { e ->
            val o = e as? JsonObject ?: return@mapNotNull null
            BallChance(o.str("key"), o.str("name"), o.str("note"), o.dbl("probability"), o.int("throws"))
        }?.sortedByDescending { it.probability } ?: emptyList()
    }

    Column(
        modifier = Modifier
            .verticalScroll(entry.scroll)
            .padding(HubDims.pad),
        verticalArrangement = Arrangement.spacedBy(HubDims.gap),
    ) {
        HubCard(kicker = "Pokémon") {
            MonPicker(
                state = s.picker,
                speciesId = s.speciesId,
                form = -1,
                onChosen = { s.speciesId = it },
                showForms = false,
                spriteBox = 80.dp,
                nameSize = 20.sp,
                maxHits = 8,
                subline = { info -> "#" + s.speciesId.toString().padStart(3, '0') + "  ·  Fangrate " + info.int("catchRate") },
            )
        }

        if (hasMon) {
            BattleCard(s, result, rules, conditions, dexSteps)
            if (balls.isNotEmpty()) {
                HubCard(kicker = "Bälle", sub = "Chance pro Wurf") {
                    balls.forEach { BallRow(it) }
                }
            }
        }
    }
}

@Composable
private fun BattleCard(
    s: CatchState,
    result: JsonObject?,
    rules: JsonObject?,
    conditions: List<JsonObject>,
    dexSteps: List<SegOption<Int>>,
) {
    HubCard(kicker = "Kampf") {
        Column {
            Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                FieldLabel("KP des Gegners", Modifier.weight(1f))
                Text(
                    text = if (s.falseSwipe) "1 KP" else "${s.hp} %",
                    fontSize = 18.sp,
                    fontWeight = FontWeight.Black,
                    color = hpColor(if (s.falseSwipe) 1 else s.hp),
                )
            }
            HpSlider(value = s.hp, onChange = { s.hp = it }, enabled = !s.falseSwipe)
            if (result != null) {
                val maxHp = result.int("maxHp")
                val now = if (s.falseSwipe) 1 else maxOf(1, (maxHp * s.hp / 100.0).roundToInt())
                Text(
                    text = "≈ $now von $maxHp KP (geschätzt aus Level und Basis-KP)",
                    fontSize = 11.sp,
                    color = HubColors.muted,
                )
            }
        }
        Toggle(label = "Trugschlag", hint = "Gegner hat genau 1 KP", checked = s.falseSwipe, onToggle = { s.falseSwipe = it })

        FieldLabel("Status", Modifier.padding(top = 4.dp))
        Segmented(options = STATUS, current = s.status, onPick = { s.status = it }, fill = true)

        StepperRow {
            Stepper(label = "Level", value = s.level, from = 1, to = 100, onEdit = { s.level = it }, modifier = Modifier.weight(1f))
            Stepper(label = "Runde", value = s.turn, from = 1, to = 99, onEdit = { s.turn = it }, modifier = Modifier.weight(1f))
        }

        // Gen 5: gefangene Arten im Pokédex – macht den Kritischen Fang möglich (und das dunkle Gras leichter)
        if (dexSteps.isNotEmpty()) {
            Picker(
                options = dexSteps,
                current = s.dexCaught,
                onPick = { s.dexCaught = it },
                label = "Gefangene Arten im Pokédex",
                modifier = Modifier.padding(top = 4.dp),
            )
            Text(
                text = if (s.dexCaught > 30) "Mit mehr Arten klappt öfter ein Kritischer Fang (nur ein Wackler)."
                       else "Kritischer Fang erst ab 31 gefangenen Arten.",
                fontSize = 11.sp,
                color = HubColors.muted,
            )
        }

        // Besondere Lagen – Bedingungen hinter einem Aufklapper (Nico: Optionen nicht alle offen zeigen)
        MoreButton(
            text = rules.str("conditionsTitle").ifEmpty { "Besondere Bälle" },
            open = s.showSpecial,
            onClick = { s.showSpecial = !s.showSpecial },
        )
        if (s.showSpecial) {
            Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                conditions.forEach { c ->
                    val key = c.str("key")
                    Toggle(
                        label = c.str("label"),
                        hint = c.str("hint"),
                        checked = s.flags[key] == true,
                        onToggle = { s.flags[key] = it },
                    )
                }
            }
        }
    }
}

/** Ein Ball: Bild, Name (+ Hinweis), Chance und Würfe für 90 %, darunter ein Balken in der Chancen-Farbe */
@Composable
private fun BallRow(b: BallChance) {
    val color = probColor(b.probability)
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            PixelSprite(url = itemSpriteUrl(b.key), box = 32.dp)
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = b.name,
                    fontSize = 14.sp,
                    fontWeight = FontWeight.Bold,
                    color = HubColors.text,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                if (b.note.isNotEmpty())
                    Text(text = b.note, fontSize = 11.sp, lineHeight = 14.sp, color = HubColors.muted)
            }
            Column(horizontalAlignment = Alignment.End) {
                Text(text = pct(b.probability), fontSize = 16.sp, fontWeight = FontWeight.Black, color = color)
                Text(text = throwsText(b.probability, b.throws), fontSize = 11.sp, color = HubColors.muted)
            }
        }
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .height(4.dp)
                .clip(RoundedCornerShape(2.dp))
                .background(HubColors.surface),
        ) {
            Box(
                modifier = Modifier
                    .fillMaxWidth(b.probability.coerceIn(0.0, 1.0).toFloat())
                    .fillMaxHeight()
                    .clip(RoundedCornerShape(2.dp))
                    .background(color),
            )
        }
    }
}
