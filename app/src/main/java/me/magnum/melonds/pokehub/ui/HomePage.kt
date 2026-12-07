package me.magnum.melonds.pokehub.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.serialization.json.JsonObject

/**
 * PokéHub Emu: Startseite – Gruppen wie im Hub, jede als Menüfenster wie im Spiel.
 * Vorlage: src/nuzlocke/desktop/qml/HomePage.qml im Desktop-Fork.
 */
@Composable
fun HomePage(entry: HubEntry, live: JsonObject?, run: JsonObject?, onOpen: (HubPage) -> Unit) {
    val data = live.obj("data")
    val state = live.str("state")

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(entry.scroll)
            .padding(HubDims.pad),
        verticalArrangement = Arrangement.spacedBy(HubDims.gap),
    ) {
        // Kopf
        Column(modifier = Modifier.padding(bottom = 4.dp), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Text(
                text = buildAnnotatedString {
                    append("Poké")
                    withStyle(SpanStyle(color = HubColors.highlight)) { append("Hub") }
                },
                fontSize = 30.sp,
                fontWeight = FontWeight.Bold,
                color = HubColors.text,
            )
            val gameName = data.str("gameName")
            if (gameName.isNotEmpty()) {
                Text(text = gameName + " · " + data.str("label"), fontSize = 13.sp, color = HubColors.muted)
            }
        }

        // Anderes Spiel geladen, für das es noch keine eigenen Daten gibt → ehrlich sagen statt still Platin zu zeigen
        if (state == "other") {
            val shape = RoundedCornerShape(12.dp)
            Text(
                text = buildAnnotatedString {
                    append("Geladen ist ")
                    withStyle(SpanStyle(fontWeight = FontWeight.Bold)) { append(live.obj("game").str("name").ifEmpty { "ein anderes Spiel" }) }
                    append(". Dafür gibt es noch keine eigenen Daten – Pokédex und Fundorte zeigen ${data.str("gameName")}.")
                },
                fontSize = 13.sp,
                color = HubColors.text,
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(shape)
                    .background(HubColors.tint(HubColors.window, HubColors.warning, 0.16f))
                    .border(1.dp, HubColors.tint(HubColors.window, HubColors.warning, 0.55f), shape)
                    .padding(horizontal = 14.dp, vertical = 12.dp),
            )
        }

        SectionLabel("Mein Spiel")
        MenuWindow {
            val party = live.arr("party")
            val teamText = if (state == "live" && party != null && party.isNotEmpty()) {
                party.joinToString(", ") { (it as? JsonObject).str("nick") }
            } else {
                "Team und Boxen live aus dem Spiel."
            }
            MenuRow(HubPage.TEAM.icon, HubPage.TEAM.title, teamText, showDivider = true) { onOpen(HubPage.TEAM) }
            // Run: nächster Kampf + Cap, sobald ein Run läuft (wie Windows)
            val runPage = run.obj("page")
            val fights = runPage.arr("fights")
            val next = runPage.int("next")
            val nextFight = if (runPage.bool("hasRun") && fights != null && next < fights.size) fights[next] as? JsonObject else null
            val capLevel = runPage.int("capLevel")
            val runText = if (nextFight != null) {
                "Als Nächstes: " + nextFight.str("kind") + " " + nextFight.str("name") + (if (capLevel > 0) " · Level-Cap $capLevel" else "")
            } else {
                "Kämpfe, Level-Cap und Friedhof."
            }
            MenuRow(HubPage.RUN.icon, HubPage.RUN.title, runText, showDivider = true) { onOpen(HubPage.RUN) }
            MenuRow(HubPage.HISTORY.icon, HubPage.HISTORY.title, "Fänge, Tode und Entwicklungen dieses Runs.", showDivider = false) { onOpen(HubPage.HISTORY) }
        }

        SectionLabel("Nachschlagen")
        MenuWindow {
            MenuRow(HubPage.POKEDEX.icon, HubPage.POKEDEX.title, "Werte, Attacken, Fundorte und Entwicklungen.", showDivider = false) { onOpen(HubPage.POKEDEX) }
        }

        SectionLabel("Rechner")
        MenuWindow {
            MenuRow(HubPage.TYPES.icon, HubPage.TYPES.title, "Typ-Effektivität für jede Kombination.", showDivider = true) { onOpen(HubPage.TYPES) }
            MenuRow(HubPage.CATCH.icon, HubPage.CATCH.title, "Fangchance für jeden Ball je nach Pokémon und Lage.", showDivider = true) { onOpen(HubPage.CATCH) }
            MenuRow(HubPage.DAMAGE.icon, HubPage.DAMAGE.title, "Schaden, KO-Chancen und Volltreffer berechnen.", showDivider = false) { onOpen(HubPage.DAMAGE) }
        }

        Text(
            text = "Zurück-Geste oder ✕: zurück zum Spiel",
            fontSize = 12.sp,
            color = HubColors.muted,
            textAlign = TextAlign.Center,
            modifier = Modifier
                .fillMaxWidth()
                .padding(top = HubDims.pad)
                .alpha(0.7f),
        )
    }
}
