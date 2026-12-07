package me.magnum.melonds.pokehub.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.items
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put

/** Ein Treffer der Kern-Ansicht „searchSpecies“ */
private data class SpeciesHit(val id: Int, val name: String, val types: List<Int>)

/**
 * PokéHub Emu: Pokédex (Vorlage: PokedexPage.qml) – Liste aller Pokémon mit Suche (Name oder Nummer), gesucht wird
 * im Kern. Antippen öffnet die Pokémon-Seite, Enter/„Suchen“ den ersten Treffer.
 */
@Composable
fun PokedexPage(entry: HubEntry, onOpen: (Int) -> Unit) {
    val query: MutableState<String> = entry.state("query") { mutableStateOf("") }
    val listState = entry.state("list") { LazyListState() }

    val resultsJson by rememberView("searchSpecies", buildJsonObject { put("query", query.value) })
    val results = remember(resultsJson) {
        (resultsJson as? JsonArray)?.mapNotNull { e ->
            val o = e as? JsonObject ?: return@mapNotNull null
            SpeciesHit(o.int("id"), o.str("name"), o.ints("types"))
        }
    }

    Column(modifier = Modifier.fillMaxSize()) {
        SearchBox(
            value = query.value,
            onValueChange = { query.value = it },
            placeholder = "Name oder Nummer",
            onAccepted = { results?.firstOrNull()?.let { onOpen(it.id) } },
            modifier = Modifier.padding(start = HubDims.pad, end = HubDims.pad, top = HubDims.pad, bottom = 8.dp),
        )

        if (results != null) {
            Text(
                text = if (query.value.isBlank()) "${results.size} Pokémon" else "${results.size} Treffer",
                fontSize = 12.sp,
                color = HubColors.muted,
                modifier = Modifier.padding(start = HubDims.pad + 4.dp, bottom = 6.dp),
            )
            LazyColumn(state = listState, modifier = Modifier.fillMaxWidth().weight(1f)) {
                items(results, key = { it.id }) { hit ->
                    SpeciesRow(hit) { onOpen(hit.id) }
                }
            }
        }
    }
}

/** Eine Zeile: Sprite, Nummer, Name, Typ-Symbole; Trennlinie eingerückt bis unter den Text */
@Composable
private fun SpeciesRow(hit: SpeciesHit, onClick: () -> Unit) {
    Box(modifier = Modifier.fillMaxWidth().height(64.dp).clickable(onClick = onClick)) {
        Row(
            modifier = Modifier.fillMaxSize().padding(horizontal = HubDims.pad),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            PixelSprite(url = spriteUrl(hit.id.toString()), box = 56.dp)
            Text(
                text = "#" + hit.id.toString().padStart(3, '0'),
                fontSize = 12.sp,
                fontFamily = FontFamily.Monospace,
                color = HubColors.muted,
                modifier = Modifier.width(40.dp),
            )
            Text(
                text = hit.name,
                fontSize = 15.sp,
                fontWeight = FontWeight.SemiBold,
                color = HubColors.text,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f),
            )
            Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                hit.types.forEach { TypeIcon(it, 22.dp) }
            }
        }
        Box(
            modifier = Modifier
                .align(Alignment.BottomStart)
                .padding(start = HubDims.pad + 68.dp)
                .fillMaxWidth()
                .height(1.dp)
                .background(HubColors.line)
        )
    }
}
