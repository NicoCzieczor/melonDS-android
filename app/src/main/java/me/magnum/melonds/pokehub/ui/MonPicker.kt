package me.magnum.melonds.pokehub.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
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
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put

/** Zustand einer Pokémon-Auswahl (sucht gerade? Suchtext) – liegt im Seitenzustand, bleibt also beim Schließen */
class MonPickerState {
    var picking by mutableStateOf(false)
    var query by mutableStateOf("")
}

/**
 * PokéHub Emu: Pokémon wählen (Vorlage: MonPicker.qml) – gewählt als Zeile (Sprite, Name, Typen, „Ändern“), sonst
 * Suchfeld mit Trefferliste. Ist noch nichts gewählt ([speciesId] 0), wird immer gesucht. Hat das Pokémon Formen,
 * gibt es darunter eine Form-Auswahl ([showForms]). [subline] = Zeile unter dem Namen (Fangrate: „#479 · Fangrate 45“).
 */
@Composable
fun MonPicker(
    state: MonPickerState,
    speciesId: Int,
    form: Int,
    onChosen: (Int) -> Unit,
    modifier: Modifier = Modifier,
    onFormChosen: (Int) -> Unit = {},
    showForms: Boolean = true,
    spriteBox: Dp = 64.dp,
    nameSize: TextUnit = 18.sp,
    maxHits: Int = 6,
    placeholder: String = "Welches Pokémon? Name oder Nummer",
    subline: (JsonObject) -> String = { "" },
) {
    val types = LocalHubTypes.current
    val focusManager = LocalFocusManager.current
    // Gibt es die Art im geladenen Spiel? (Victini gewählt, dann Platin geladen → nein → Suche)
    val count = LocalHubInfo.current.speciesCount
    val exists = speciesId > 0 && (count == 0 || speciesId <= count)
    val picking = state.picking || !exists

    val infoJson by rememberView("speciesDetail", buildJsonObject { put("id", if (exists) speciesId else 0); put("form", form) })
    val info = (infoJson as? JsonObject)?.takeIf { exists && it.containsKey("name") }

    fun stopPicking() {
        state.picking = false
        state.query = ""
        focusManager.clearFocus()
    }

    Column(modifier = modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        if (!picking && info != null) {
            // gewählt
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                PixelSprite(url = spriteUrl(info.str("sprite")), box = spriteBox, modifier = Modifier.align(Alignment.CenterVertically))
                Column(
                    modifier = Modifier.weight(1f).align(Alignment.CenterVertically),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    Text(
                        text = info.str("name"),
                        fontSize = nameSize,
                        fontWeight = FontWeight.Black,
                        color = HubColors.text,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    val sub = subline(info)
                    if (sub.isNotEmpty())
                        Text(text = sub, fontSize = 13.sp, color = HubColors.muted)
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        info.ints("types").forEach { t -> TypeChip(typeId = t, text = types.nameOf(t), small = true) }
                    }
                }
                SmallButton(text = "Ändern", onClick = { state.picking = true })
            }

            val forms = info.arr("forms")?.mapNotNull { (it as? JsonObject)?.let { f -> SegOption(f.int("index"), f.str("name")) } }
                ?: emptyList()
            if (showForms && forms.isNotEmpty())
                Picker(options = forms, current = form, onPick = onFormChosen, label = "Form")
        }

        if (picking) {
            val hitsJson by rememberView("searchSpecies", buildJsonObject { put("query", state.query) })
            val hits = remember(hitsJson) {
                (hitsJson as? JsonArray)?.take(maxHits)?.mapNotNull { e ->
                    val o = e as? JsonObject ?: return@mapNotNull null
                    o.int("id") to o.str("name")
                } ?: emptyList()
            }
            fun choose(id: Int) {
                stopPicking()
                onChosen(id)
            }

            SearchBox(
                value = state.query,
                onValueChange = { state.query = it },
                placeholder = placeholder,
                onAccepted = { hits.firstOrNull()?.let { choose(it.first) } },
                actionText = if (speciesId > 0) "Abbrechen" else "",
                onAction = ::stopPicking,
                autoFocus = speciesId > 0,
            )
            Column {
                hits.forEach { (id, name) -> HitRow(id, name) { choose(id) } }
            }
        }
    }
}

/** Ein Treffer: Sprite, Nummer, Name */
@Composable
private fun HitRow(id: Int, name: String, onClick: () -> Unit) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .height(60.dp)
            .clip(RoundedCornerShape(10.dp))
            .clickable(onClick = onClick)
            .padding(horizontal = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        // gleiche Größe wie im Pokédex: 2× auf dem Pixel 8, große Pokémon kaum beschnitten
        PixelSprite(url = spriteUrl(id.toString()), box = 56.dp)
        Text(
            text = "#" + id.toString().padStart(3, '0'),
            fontSize = 12.sp,
            fontFamily = FontFamily.Monospace,
            color = HubColors.muted,
            modifier = Modifier.width(40.dp),
        )
        Text(
            text = name,
            fontSize = 15.sp,
            fontWeight = FontWeight.SemiBold,
            color = HubColors.text,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.weight(1f),
        )
    }
}
