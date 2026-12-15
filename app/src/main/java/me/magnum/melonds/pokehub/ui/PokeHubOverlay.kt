package me.magnum.melonds.pokehub.ui

import androidx.activity.compose.BackHandler
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import android.content.pm.ApplicationInfo
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.material.Icon
import androidx.compose.material.IconButton
import androidx.compose.material.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.intOrNull
import kotlinx.serialization.json.jsonArray
import kotlinx.serialization.json.jsonObject
import me.magnum.melonds.R
import me.magnum.melonds.pokehub.DuoNative
import me.magnum.melonds.pokehub.PokeHubNative
import java.io.File

/**
 * PokéHub Emu: die PokéHub-Seiten als Vollbild über dem Spiel (Nico, 07.12.2026). Das Spiel läuft darunter weiter:
 * Die Seite wird bewusst NICHT in EmulatorActivity.activeOverlays eingetragen – sonst würde nichts pausiert, aber
 * Controller-Eingaben gingen nicht mehr ans Spiel. Zurück-Geste: eine Seite zurück, auf der Startseite zum Spiel.
 */
@Composable
fun PokeHubOverlay(controller: PokeHubController) {
    // Bildschirmtastatur weg, sobald PokéHub zugeht oder die Seite wechselt (sonst bliebe sie über dem Spiel stehen)
    val keyboard = LocalSoftwareKeyboardController.current
    val focusManager = LocalFocusManager.current
    LaunchedEffect(controller.isOpen, controller.stack.size) {
        focusManager.clearFocus(force = true)
        keyboard?.hide()
    }

    // Phase 8: dezentes Schild bei einer Erstbegegnung (nur bei geschlossenem PokéHub)
    EncounterBadge(controller)

    AnimatedVisibility(
        visible = controller.isOpen,
        enter = fadeIn(tween(150)) + slideInVertically(tween(200)) { it / 16 },
        exit = fadeOut(tween(120)),
    ) {
        PokeHubTheme {
            BackHandler(enabled = controller.isOpen) { controller.back() }
            LivePolling(controller)

            // Einmal geladen, für alle Seiten: Typen (Namen) und die Typ-Grafik
            val types by rememberView("types")
            val typeSheet by rememberTypeSheet()
            val data = controller.live.obj("data")
            CompositionLocalProvider(
                LocalHubTypes provides remember(types) { parseTypes(types) },
                LocalTypeSheet provides typeSheet,
                LocalHubInfo provides HubInfo(
                    gameName = data.str("gameName"),
                    dataLabel = data.str("label"),
                    revision = data.dbl("revision").toLong(),
                    generation = data.int("generation").takeIf { it > 0 } ?: 4,
                    speciesCount = data.int("speciesCount"),
                    spriteBase = data.str("spriteBase"),
                ),
                LocalHubController provides controller,
            ) {
                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .background(HubColors.bg)
                        // Jede Berührung landet hier und nie bei den Bildschirmtasten darunter: Die ComposeView reicht eine
                        // Berührung nur weiter, wenn kein pointerInput sie bekommen hat.
                        .pointerInput(Unit) {
                            awaitPointerEventScope {
                                while (true) awaitPointerEvent()
                            }
                        }
                        .windowInsetsPadding(WindowInsets.safeDrawing)
                ) {
                    Column(modifier = Modifier.fillMaxSize()) {
                        val top = controller.stack.last()
                        HubTopBar(
                            title = top.title,
                            canGoBack = controller.stack.size > 1,
                            onBack = controller::back,
                            onClose = controller::close,
                        )
                        AnimatedContent(
                            targetState = controller.stack.size to top,
                            transitionSpec = {
                                // vorwärts: neue Seite kommt von rechts, zurück: von links
                                val forward = targetState.first >= initialState.first
                                (slideInHorizontally(tween(200)) { if (forward) it / 4 else -it / 4 } + fadeIn(tween(200)))
                                    .togetherWith(slideOutHorizontally(tween(200)) { if (forward) -it / 4 else it / 4 } + fadeOut(tween(150)))
                            },
                            label = "PokeHubPage",
                        ) { (_, shown) ->
                            // Seiten sind fürs Hochformat gebaut: im Querformat/Tablet höchstens handybreit, mittig
                            Box(modifier = Modifier.fillMaxSize(), contentAlignment = Alignment.TopCenter) {
                                Box(modifier = Modifier.widthIn(max = 600.dp)) {
                                    when (shown.page) {
                                        HubPage.HOME -> HomePage(shown, controller.live, controller.run, controller.duo, onOpen = controller::open)
                                        HubPage.TEAM -> TeamPage(shown, controller)
                                        HubPage.RUN -> RunPage(shown, controller)
                                        HubPage.HISTORY -> HistoryPage(shown, controller)
                                        HubPage.TYPES -> TypesPage(shown)
                                        HubPage.POKEDEX -> PokedexPage(shown, onOpen = { controller.open(HubPage.POKEMON, it) })
                                        HubPage.POKEMON -> PokemonPage(shown, onOpenSpecies = { controller.open(HubPage.POKEMON, it) })
                                        HubPage.CATCH -> CatchPage(shown)
                                        HubPage.DAMAGE -> DamagePage(shown)
                                        HubPage.DUO -> DuoPage(shown, controller)
                                        HubPage.ROUTES -> RoutesPage(shown, controller)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

/**
 * Fragt alle 250 ms die Revisionen von Live-Stand und Run ab (billig) und holt die JSONs nur bei einem neuen Stand –
 * wie Desktop. Der Run (Cap, Story-Kämpfe) hängt auch am Live-Stand, das Protokoll nur am Run.
 */
@Composable
private fun LivePolling(controller: PokeHubController) {
    val context = LocalContext.current
    LaunchedEffect(Unit) {
        // Nur Dev-App: Vorschau-Datei für die Run-Seite (wie previewRunPage am Desktop), siehe withRunPreview
        val debuggable = (context.applicationInfo.flags and ApplicationInfo.FLAG_DEBUGGABLE) != 0
        val previewFile = File(context.filesDir, "preview-run.json")
        var seenLive = Long.MIN_VALUE   // beim Öffnen immer einmal lesen
        var seenRun = Long.MIN_VALUE
        var seenData = Long.MIN_VALUE   // andere Daten (ROM/Original) → alles neu, Namen im Protokoll inklusive
        var seenDuo = Long.MIN_VALUE
        var seenDuoData = Long.MIN_VALUE
        var seenLinks = Long.MIN_VALUE
        var seenBattle = Long.MIN_VALUE
        var seenRoutesDuo = Long.MIN_VALUE
        while (isActive) {
            // Duo: Status, beide Seiten, KP des Partners (eigene Revision im Duo-Client)
            val duoRevision = DuoNative.revision()
            val duoData = PokeHubNative.dataRevision()
            if (duoRevision != seenDuo || duoData != seenDuoData) {
                seenDuo = duoRevision
                seenDuoData = duoData
                withContext(Dispatchers.Default) { parseObject(DuoNative.pageJson()) }?.let { controller.duo = it }
                // Paare: eigene Revision – steigt nicht bei KP-Änderungen des Partners, dann bleibt die Liste stehen
                val links = withContext(Dispatchers.Default) {
                    val revision = DuoNative.linksRevision()
                    if (revision != seenLinks) revision to parseObject(DuoNative.linksJson()) else null
                }
                if (links != null) {
                    seenLinks = links.first
                    controller.duoLinks = links.second
                }
            }

            val liveRevision = PokeHubNative.liveRevision()
            val runRevision = PokeHubNative.runRevision()
            val dataRevision = PokeHubNative.dataRevision()
            val battleRevision = PokeHubNative.battleRevision()
            // Begegnungen: hängen an Live-Stand (Ort), Run, Kampf und den Sperren des Duo-Partners
            if (liveRevision != seenLive || runRevision != seenRun || dataRevision != seenData || battleRevision != seenBattle
                || duoRevision != seenRoutesDuo) {
                seenBattle = battleRevision
                seenRoutesDuo = duoRevision
                withContext(Dispatchers.Default) { parseObject(PokeHubNative.routesJson()) }?.let { controller.routes = it }
            }
            if (liveRevision != seenLive || runRevision != seenRun || dataRevision != seenData) {
                val logToo = runRevision != seenRun || dataRevision != seenData
                seenLive = liveRevision
                seenRun = runRevision
                seenData = dataRevision
                val (live, run, log) = withContext(Dispatchers.Default) {
                    Triple(
                        parseObject(PokeHubNative.liveJson()),
                        parseObject(PokeHubNative.runJson())?.let { if (debuggable) withRunPreview(it, previewFile) else it },
                        if (logToo) runCatching { Json.parseToJsonElement(PokeHubNative.runLogJson()).jsonArray }.getOrNull() else null,
                    )
                }
                if (live != null) {
                    controller.live = live
                    controller.liveCount++
                }
                if (run != null)
                    controller.run = run
                if (log != null)
                    controller.runLog = log
            }
            delay(250)
        }
    }
}

private fun parseObject(text: String): JsonObject? = runCatching { Json.parseToJsonElement(text).jsonObject }.getOrNull()

/**
 * Nur zum Prüfen der Run-Seite ohne passenden Spielstand (alle Test-Stände haben den Champ-Titel): Liegt in der
 * Dev-App `files/preview-run.json`, überschreiben deren Felder die der Run-Seite (wie previewRunPage am Desktop),
 * z. B. {"next":22,"capLevel":53,"hasRun":true}. "doneUpTo": N setzt zusätzlich Kämpfe 0 … N-1 auf geschafft, den
 * Rest auf offen (früher Spielstand). Hinlegen per adb (run-as), danach wieder löschen.
 */
private fun withRunPreview(run: JsonObject, file: File): JsonObject {
    val preview = runCatching { if (file.exists()) parseObject(file.readText()) else null }.getOrNull() ?: return run
    val page = (run["page"] as? JsonObject).orEmpty()
    var merged = page + preview
    val upTo = (preview["doneUpTo"] as? JsonPrimitive)?.intOrNull
    if (upTo != null) {
        val fights = (page["fights"] as? JsonArray).orEmpty().mapIndexed { i, f ->
            JsonObject((f as? JsonObject).orEmpty() + ("done" to JsonPrimitive(i < upTo)))
        }
        merged = merged + ("fights" to JsonArray(fights)) + ("doneCount" to JsonPrimitive(upTo))
    }
    return JsonObject(run + ("page" to JsonObject(merged)))
}

/** Kopfzeile: Zurück (nur auf Unterseiten), Titel, ✕ = zurück zum Spiel. Startseite: verschmilzt mit dem Hintergrund. */
@Composable
private fun HubTopBar(title: String, canGoBack: Boolean, onBack: () -> Unit, onClose: () -> Unit) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .height(HubDims.toolbarHeight)
            .background(if (canGoBack) HubColors.window else HubColors.bg)
            .padding(horizontal = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (canGoBack) {
            IconButton(onClick = onBack) {
                Icon(painterResource(R.drawable.pokehub_ic_back), contentDescription = "Zurück", tint = Color.Unspecified)
            }
        } else {
            Spacer(Modifier.width(12.dp))
        }
        Text(
            text = title,
            fontSize = 19.sp,
            fontWeight = FontWeight.SemiBold,
            color = HubColors.text,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.weight(1f),
        )
        IconButton(onClick = onClose) {
            Icon(painterResource(R.drawable.pokehub_ic_close), contentDescription = "Zurück zum Spiel", tint = HubColors.muted)
        }
    }
}

/**
 * Für jedes Textfeld in PokéHub: meldet dem Controller, ob es den Fokus hat. Solange, bekommt das Spiel keine Tasten
 * einer echten Tastatur (EmulatorActivity.dispatchKeyEvent) – sonst würde z. B. eine auf „A“ gelegte Taste beim
 * Tippen im Spiel drücken. Controller-Tasten gehen weiter ans Spiel.
 */
fun Modifier.hubTextInput(controller: PokeHubController): Modifier = onFocusChanged { controller.textInputFocused = it.isFocused }

/** Der Controller für Bausteine tief in den Seiten (Suchfeld → [hubTextInput]) */
val LocalHubController = staticCompositionLocalOf<PokeHubController?> { null }
