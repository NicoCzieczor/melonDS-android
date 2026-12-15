package me.magnum.melonds.pokehub.ui

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.os.Build
import android.widget.Toast
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsFocusedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.DropdownMenu
import androidx.compose.material.DropdownMenuItem
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.input.OffsetMapping
import androidx.compose.ui.text.input.TransformedText
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import me.magnum.melonds.R
import me.magnum.melonds.pokehub.DuoTransport

/**
 * PokéHub Emu, Duo: Session erstellen oder per Code beitreten (7c), dann oben eine schmale Code-Zeile und die Reiter
 * Team | Box | Friedhof | Offen (Nico, 08.12.2026) – beide bleiben stehen, nur der Inhalt scrollt. Team = beide Teams
 * als Kacheln wie im Spiel (KP des Partners auch im Kampf), klein unten links der Partner; die anderen Reiter in
 * [DuoLinks.kt]. Kachel/Zeile antippen → Paar-Schublade. Daten: [PokeHubController.duo] = views::duoPage,
 * [PokeHubController.duoLinks] = views::duoLinks.
 */
private class DuoState {
    var code by mutableStateOf("")
    var codeTouched = false              // Feld einmal mit dem letzten Code vorbelegt
    var confirmLeave by mutableStateOf(false)
    var menu by mutableStateOf(false)    // ⋯ an der Code-Zeile
    var view by mutableStateOf("team")   // "team" | "box" | "grave" | "open"
    val pairs = PairSheetState()          // Paar-Schublade
    private val scrolls = mutableMapOf<String, ScrollState>()
    fun scroll(view: String) = scrolls.getOrPut(view) { ScrollState(0) }   // jeder Reiter behält seine Stelle
}

private val OnlineGreen = Color(0xFF50E880)
private val ErrorRed = Color(0xFFFF8F9F)
private val TABS = listOf("team" to "Team", "box" to "Box", "grave" to "Friedhof", "open" to "Offen")

@Composable
fun DuoPage(entry: HubEntry, controller: PokeHubController) {
    val s = entry.state("duo") { DuoState() }
    val page = controller.duo
    val status = page.obj("status")
    val mySlot = page.int("mySlot")

    // Nach dem Verlassen (oder Neustart ohne Session): Feld mit dem letzten Code vorbelegen – ein Tipp, und man ist wieder drin
    val lastCode = status.str("lastCode")
    LaunchedEffect(lastCode, mySlot) {
        if (mySlot == 0 && !s.codeTouched && s.code.isEmpty() && lastCode.isNotEmpty()) {
            s.code = lastCode
            s.codeTouched = true
        }
    }
    val error = status.str("error")
    val links = controller.duoLinks
    val partnerName = page.obj("partner").str("name").ifEmpty { "Partner" }

    BoxWithConstraints(modifier = Modifier.fillMaxSize()) {
        val pageHeight = maxHeight
        if (mySlot == 0) {
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .verticalScroll(entry.scroll)
                    .padding(HubDims.pad),
                verticalArrangement = Arrangement.spacedBy(HubDims.gap),
            ) {
                if (error.isNotEmpty())
                    ErrorBox(errorText(error)) { DuoTransport.clearError() }
                NoSession(s, busy = status.str("busy"))
            }
        } else {
            Column(modifier = Modifier.fillMaxSize()) {
                // Klebt oben: Code-Zeile + Reiter
                Column(
                    modifier = Modifier.padding(start = HubDims.pad, end = HubDims.pad, top = 12.dp, bottom = 10.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    if (error.isNotEmpty())
                        ErrorBox(errorText(error)) { DuoTransport.clearError() }
                    SessionBar(s, status, mySlot, partner = page.obj("partner"))
                    if (s.confirmLeave)   // im festen Kopf – im Inhalt wäre sie weiter unten nicht zu sehen
                        LeaveConfirm(s, status.str("code"))
                    DuoTabs(current = s.view, todo = links.int("todo")) { s.view = it }
                }
                Box(Modifier.fillMaxWidth().height(1.dp).background(HubColors.line))
                Column(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                        .verticalScroll(s.scroll(s.view))
                        .padding(HubDims.pad),
                    verticalArrangement = Arrangement.spacedBy(HubDims.gap),
                ) {
                    val openRows: (List<String>) -> Unit = { ids -> s.pairs.open(ids, links) }
                    // Verschiedene Spiele (Platin ↔ S2/W2): keine Paare – Grund vom Kern (duo::sameGame), auf jedem Reiter
                    val mismatch = page.str("mismatch")
                    if (mismatch.isNotEmpty())
                        Text(text = mismatch, fontSize = 13.sp, color = HubColors.warning, textAlign = TextAlign.Center, modifier = Modifier.fillMaxWidth())
                    when {
                        s.view == "team" -> TeamTab(s, page, status, controller)
                        links == null -> if (mismatch.isEmpty()) Hint(
                            if (page.obj("partner") == null) "Sobald dein Partner beigetreten ist, siehst du hier eure Paare."
                            else "Lade deinen Spielstand im Spiel („Weiter“) – dann erscheinen eure Paare."
                        )
                        s.view == "box" -> BoxTab(links, partnerName, openRows)
                        s.view == "grave" -> GraveTab(links, openRows)
                        else -> OpenTab(links, partnerName, openRows, onPick = { ids, key -> s.pairs.openPick(ids, links, key) })
                    }
                }
            }
        }

        // Paar-Schublade: zeigt immer den neuesten Stand der Zeilen; ohne Session/Partner (links == null) zu
        val visible = mySlot != 0 && links != null && s.pairs.rows(links).isNotEmpty()
        HubSheet(sheet = s.pairs.sheet, visible = visible, maxHeight = pageHeight * 0.88f, onDismiss = { s.pairs.hide() }) {
            if (visible)
                PairSheet(links, s.pairs, partnerName, onPokedex = { m ->
                    s.pairs.hide()
                    controller.openPokemon(m.int("species"), m.int("form"), m.bool("female"))
                })
        }
    }
}

// ── Ohne Session: erstellen oder beitreten ──

@Composable
private fun NoSession(s: DuoState, busy: String) {
    Column(
        modifier = Modifier.fillMaxWidth().padding(top = 8.dp, bottom = 4.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        IconCircle(icon = R.drawable.pokehub_ic_duo, size = 72.dp, iconSize = 36.dp, base = HubColors.bg)
        Text(
            text = "Verbinde dich mit deinem Soul-Link-Partner. Ihr seht dann gegenseitig eure Teams – live, auch die KP im Kampf.",
            fontSize = 14.sp,
            color = HubColors.muted,
            textAlign = TextAlign.Center,
        )
    }

    HubCard(kicker = "Neue Session", sub = "Du bekommst einen Code, den du deinem Partner schickst.") {
        BigButton(
            text = if (busy == "create") "Erstelle …" else "Session erstellen",
            enabled = busy.isEmpty(),
            onClick = { DuoTransport.create() },
        )
    }

    HubCard(kicker = "Beitreten", sub = "Code von deinem Partner eingeben.") {
        val keyboard = LocalSoftwareKeyboardController.current
        val ready = s.code.length == 6 && busy.isEmpty()
        val join = {
            if (ready) {
                keyboard?.hide()
                DuoTransport.join(s.code)
            }
        }
        CodeField(value = s.code, onValueChange = { s.code = it }, onDone = join)
        BigButton(
            text = if (busy == "join") "Trete bei …" else "Beitreten",
            enabled = ready,
            onClick = join,
        )
    }
}

/**
 * 6 Zeichen 0–9/A–Z. Groß nur in der Anzeige ([UppercaseCodes]): Würde der Text selbst beim Tippen umgewandelt, brächte
 * das die Wortvorschläge der Tastatur durcheinander (im AVD gingen dabei Zeichen verloren). Der Kern nimmt beides.
 */
@Composable
private fun CodeField(value: String, onValueChange: (String) -> Unit, onDone: () -> Unit) {
    val controller = LocalHubController.current
    val interaction = remember { MutableInteractionSource() }
    val focused by interaction.collectIsFocusedAsState()
    val shape = RoundedCornerShape(12.dp)
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .height(56.dp)
            .clip(shape)
            .background(HubColors.surface)
            .border(if (focused) 2.dp else 1.dp, if (focused) HubColors.accent else HubColors.line, shape),
        contentAlignment = Alignment.Center,
    ) {
        BasicTextField(
            value = value,
            onValueChange = { text -> onValueChange(text.filter { it in 'A'..'Z' || it in 'a'..'z' || it in '0'..'9' }.take(6)) },
            visualTransformation = UppercaseCodes,
            singleLine = true,
            textStyle = TextStyle(
                fontSize = 26.sp,
                fontFamily = FontFamily.Monospace,
                fontWeight = FontWeight.Bold,
                letterSpacing = 6.sp,
                color = HubColors.text,
                textAlign = TextAlign.Center,
            ),
            cursorBrush = SolidColor(HubColors.accent),
            interactionSource = interaction,
            keyboardOptions = KeyboardOptions(
                capitalization = KeyboardCapitalization.Characters,
                autoCorrectEnabled = false,
                imeAction = ImeAction.Go,
            ),
            keyboardActions = KeyboardActions(onGo = { onDone() }),
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp)
                .let { if (controller != null) it.hubTextInput(controller) else it },
        )
        if (value.isEmpty()) {
            Text(
                text = "ABC123",
                fontSize = 26.sp,
                fontFamily = FontFamily.Monospace,
                fontWeight = FontWeight.Bold,
                letterSpacing = 6.sp,
                color = HubColors.tint(HubColors.surface, HubColors.muted, 0.45f),
            )
        }
    }
}

// ── In der Session ──

/** Schmale Code-Zeile: Code (antippen = kopieren), wer online ist, ⋯ = Kopieren / Teilen / Verlassen */
@Composable
private fun SessionBar(s: DuoState, status: JsonObject?, mySlot: Int, partner: JsonObject?) {
    val context = LocalContext.current
    val code = status.str("code")
    val online = status.str("state") == "online"
    val partnerOnline = status.bool("partnerOnline")
    val shape = RoundedCornerShape(14.dp)
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(Brush.verticalGradient(listOf(HubColors.cardTop, HubColors.cardBottom)))
            .border(1.dp, HubColors.line, shape)
            .padding(start = 8.dp, end = 2.dp, top = 2.dp, bottom = 2.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        CodeText(
            code = code,
            fontSize = 18.sp,
            color = HubColors.accent,
            modifier = Modifier
                .clip(RoundedCornerShape(8.dp))
                .clickable { copyCode(context, code) }
                .padding(horizontal = 4.dp, vertical = 8.dp),
        )
        Spacer(Modifier.weight(1f))
        if (online) {
            Presence("Du", true)
            Presence(if (partner == null) "Kein Partner" else partner.str("name").ifEmpty { "Partner" }, partnerOnline)
        } else {
            // Ohne eigene Verbindung wissen wir nicht, ob der Partner da ist
            Presence("Keine Verbindung …", false)
        }
        Box {
            Text(
                text = "⋯",
                fontSize = 20.sp,
                fontWeight = FontWeight.Bold,
                color = HubColors.muted,
                modifier = Modifier
                    .clip(RoundedCornerShape(50))
                    .clickable { s.menu = true }
                    .padding(horizontal = 12.dp, vertical = 6.dp),
            )
            DropdownMenu(expanded = s.menu, onDismissRequest = { s.menu = false }, modifier = Modifier.background(HubColors.window)) {
                MenuItem("Code kopieren") { s.menu = false; copyCode(context, code) }
                MenuItem("Code teilen") { s.menu = false; shareCode(context, code) }
                MenuItem("Session verlassen (Spieler $mySlot)") { s.menu = false; s.confirmLeave = true }
            }
        }
    }
}

@Composable
private fun MenuItem(text: String, onClick: () -> Unit) {
    DropdownMenuItem(onClick = onClick) {
        Text(text = text, fontSize = 14.sp, color = HubColors.text)
    }
}

/** Reiter wie der schlichte Umschalter; „Offen“ mit Zahl, solange etwas zu klären ist */
@Composable
private fun DuoTabs(current: String, todo: Int, onPick: (String) -> Unit) {
    val pill = RoundedCornerShape(50)
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .height(42.dp)
            .clip(pill)
            .background(HubColors.surface)
            .border(1.dp, HubColors.line, pill)
            .padding(4.dp),
    ) {
        TABS.forEach { (key, text) ->
            val on = key == current
            Row(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxHeight()
                    .clip(pill)
                    .background(if (on) HubColors.accent else HubColors.surface)
                    .clickable { onPick(key) },
                horizontalArrangement = Arrangement.Center,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(text = text, fontSize = 13.sp, fontWeight = FontWeight.Bold, color = if (on) HubColors.accentText else HubColors.muted, maxLines = 1)
                if (key == "open" && todo > 0) {
                    Spacer(Modifier.width(5.dp))
                    Box(
                        modifier = Modifier.heightIn(min = 18.dp).widthIn(min = 18.dp).clip(CircleShape).background(HubColors.warning).padding(horizontal = 4.dp),
                        contentAlignment = Alignment.Center,
                    ) {
                        Text(text = todo.toString(), fontSize = 11.sp, fontWeight = FontWeight.Black, color = HubColors.accentText)
                    }
                }
            }
        }
    }
}

/** Reiter Team: Partner zuerst (sein Team ist das Neue), dann das eigene – Kacheln wie im Spiel */
@Composable
private fun TeamTab(s: DuoState, page: JsonObject?, status: JsonObject?, controller: PokeHubController) {
    val me = page.obj("me")
    val partner = page.obj("partner")
    val online = status.str("state") == "online"
    if (partner == null) {
        Hint("Schick deinem Partner den Code (⋯ oben rechts). Sobald er beitritt, erscheint hier sein Team.")
    } else {
        TeamBlock(s, partner, title = partner.str("name").ifEmpty { "Partner" }, live = status.bool("partnerOnline"), battle = partner.bool("battle"), controller = controller)
    }
    if (me == null) {
        SectionLabel("Du")
        Hint("Lade deinen Spielstand im Spiel („Weiter“) – dein Team wird dann automatisch geteilt.")
    } else {
        TeamBlock(s, me, title = me.str("name").ifEmpty { "Du" } + " (du)", live = online, battle = controller.live.bool("inBattle"), controller = controller)
    }
}

/** Verlassen mit Rückfrage (über ⋯) */
@Composable
private fun LeaveConfirm(s: DuoState, code: String) {
    ConfirmBox(
        title = "Session verlassen?",
        text = "Dein Partner bleibt drin – mit dem Code $code kommst du jederzeit wieder rein.",
        ok = "Verlassen",
        onCancel = { s.confirmLeave = false },
        onOk = {
            s.confirmLeave = false
            s.code = code
            s.codeTouched = true
            DuoTransport.leave()
        },
    )
}

/** Ein Team (6 Kacheln wie auf der Team-Seite) mit Name, Orden und Live/Kampf/Letzter Stand */
@Composable
private fun TeamBlock(s: DuoState, side: JsonObject, title: String, live: Boolean, battle: Boolean, controller: PokeHubController) {
    Row(modifier = Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        Column(modifier = Modifier.weight(1f)) {
            Text(text = title, fontSize = 16.sp, fontWeight = FontWeight.Bold, color = HubColors.text)
            Text(
                text = (if (side.bool("champion")) "Champ" else side.int("badges").toString() + " Orden") +
                    " · " + side.str("playTime") + " h" +
                    (if (side.int("dead") > 0) " · " + side.int("dead") + " tot" else ""),
                fontSize = 12.sp,
                color = HubColors.muted,
            )
        }
        LiveChip(lost = !live, inBattle = live && battle)
    }
    val team = side.arr("team").objects()
    if (team.isEmpty()) {
        Hint("Noch keine Pokémon im Team.")
        return
    }
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        team.chunked(2).forEach { pair ->
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                pair.forEach { m ->
                    val death = if (m.bool("dead")) JsonObject(mapOf("level" to JsonPrimitive(m.int("deathLevel")))) else null
                    val links = controller.duoLinks
                    val key = m.str("key")
                    MonTile(
                        m, death, capLevel = null,
                        onClick = {
                            val ids = links.obj("byKey").ids(key)
                            if (ids.isNotEmpty()) s.pairs.open(ids, links, mon = m)
                            else controller.openPokemon(m.int("species"), m.int("form"), m.bool("female"))
                        },
                        modifier = Modifier.weight(1f),
                        mark = links.obj("marks").obj(key),
                        partners = links.obj("partners").arr(key).objects(),
                    )
                }
                if (pair.size < 2)
                    Spacer(Modifier.weight(1f))
            }
        }
    }
}

// ── Bausteine ──

/**
 * Session-Code groß zum Ablesen. Codes enthalten O und 0 (Server-Alphabet 0–9/A–Z), und die Monospace-Schrift von
 * Android (Droid Sans Mono) zeichnet beide fast gleich → die Null bekommt einen Schrägstrich.
 */
@Composable
private fun CodeText(code: String, modifier: Modifier = Modifier, fontSize: TextUnit = 38.sp, color: Color = HubColors.text) {
    val big = fontSize.value > 24f
    Row(modifier = modifier, horizontalArrangement = Arrangement.spacedBy(if (big) 6.dp else 2.dp)) {
        code.forEach { ch ->
            Text(
                text = ch.toString(),
                fontSize = fontSize,
                fontFamily = FontFamily.Monospace,
                fontWeight = FontWeight.Bold,
                color = color,
                modifier = if (ch != '0') Modifier else Modifier.drawWithContent {
                    drawContent()
                    drawLine(
                        color = color,
                        start = Offset(size.width * 0.74f, size.height * 0.27f),
                        end = Offset(size.width * 0.26f, size.height * 0.73f),
                        strokeWidth = (if (big) 3f else 1.5f).dp.toPx(),
                    )
                },
            )
        }
    }
}

@Composable
private fun Presence(text: String, on: Boolean) {
    Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(8.dp).clip(CircleShape).background(if (on) OnlineGreen else HubColors.muted))
        Text(text = text, fontSize = 13.sp, color = if (on) HubColors.text else HubColors.muted)
    }
}

@Composable
private fun Hint(text: String) {
    Text(text = text, fontSize = 13.sp, color = HubColors.muted, textAlign = TextAlign.Center, modifier = Modifier.fillMaxWidth().padding(vertical = 4.dp))
}

/** Großer Knopf in Akzentfarbe (Erstellen, Beitreten); gesperrt grau */
@Composable
private fun BigButton(text: String, enabled: Boolean, onClick: () -> Unit) {
    val shape = RoundedCornerShape(12.dp)
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .height(48.dp)
            .clip(shape)
            .background(if (enabled) HubColors.accent else HubColors.surface)
            .clickable(enabled = enabled, onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            text = text,
            fontSize = 15.sp,
            fontWeight = FontWeight.Bold,
            color = if (enabled) HubColors.accentText else HubColors.muted,
        )
    }
}

@Composable
private fun ErrorBox(text: String, onDismiss: () -> Unit) {
    val shape = RoundedCornerShape(12.dp)
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(HubColors.tint(HubColors.window, ErrorRed, 0.14f))
            .border(1.dp, HubColors.tint(HubColors.window, ErrorRed, 0.55f), shape)
            .padding(start = 14.dp, top = 10.dp, bottom = 10.dp, end = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(text = text, fontSize = 13.sp, color = HubColors.text, modifier = Modifier.weight(1f))
        Text(
            text = "✕",
            fontSize = 14.sp,
            color = HubColors.muted,
            modifier = Modifier
                .clip(RoundedCornerShape(50))
                .clickable(onClick = onDismiss)
                .padding(10.dp),
        )
    }
}

/** Fehler des Duo-Clients (core/duo_client status().error) auf Deutsch */
private fun errorText(error: String): String = when (error) {
    "not_found" -> "Diesen Code gibt es nicht (vertippt oder abgelaufen)."
    "full" -> "Die Session ist schon voll – zwei Spieler sind drin."
    "too_many" -> "Zu viele Fehlversuche. Versuch es in einer Stunde nochmal."
    "website" -> "Das ist eine Session der Website. Die App braucht eine eigene – erstelle eine neue."
    "lost" -> "Du bist nicht mehr in der Session (Platz übernommen oder Session gelöscht)."
    "offline" -> "Keine Verbindung zum Server. Bist du online?"
    else -> "Das hat nicht geklappt. Versuch es nochmal."
}

/** Nur ASCII-Buchstaben/Ziffern (siehe CodeField) → gleiche Länge, Positionen bleiben */
private val UppercaseCodes = VisualTransformation { text -> TransformedText(AnnotatedString(text.text.uppercase()), OffsetMapping.Identity) }

private fun copyCode(context: Context, code: String) {
    val clipboard = context.getSystemService(ClipboardManager::class.java) ?: return
    clipboard.setPrimaryClip(ClipData.newPlainText("PokéHub Duo-Code", code))
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU)   // ab Android 13 zeigt das System selbst etwas an
        Toast.makeText(context, "Code kopiert", Toast.LENGTH_SHORT).show()
}

private fun shareCode(context: Context, code: String) {
    val send = Intent(Intent.ACTION_SEND)
        .setType("text/plain")
        .putExtra(Intent.EXTRA_TEXT, "Komm in meine PokéHub-Duo-Session! Code: $code")
    context.startActivity(Intent.createChooser(send, "Code teilen"))
}
