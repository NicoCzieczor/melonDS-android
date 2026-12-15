// PokéHub Emu – Teil des melonDS-Android-Forks, GPL-3.0
//
// Andockstelle zwischen melonDS Android und nuzlocke-core (Kopie in cpp/nuzlocke, siehe KOPIE-NICHT-BEARBEITEN.txt).
// Gegenstück zu src/nuzlocke/desktop/PokeHub.cpp im Desktop-Fork.
//
// Threads:
//  - onFrame() kommt aus dem Emu-Thread direkt nach RunFrame() → nur Session::onFrame (kopiert alle 15 Frames den RAM).
//  - onRomLoaded() kommt aus dem Thread, der die ROM lädt (JNI-Aufruf aus Kotlin).
//  - setup() und alle Abfragen (liveJson, runJson, boxJson …) kommen aus Kotlin (PokeHubNative), beliebiger Thread.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace melonDS { class NDS; }

namespace pokehub {

// Beim App-Start vor setup, je Datei einmal: Originaldaten aus den Assets (name z. B. „pt-original.json“,
// „b2w2-original.json“ – GameId::dataFile). Geladen wird eine Datei erst, wenn ein Spiel sie braucht.
void addDataFile(const std::string& name, std::string json);

// Einmal beim App-Start, nach addDataFile: filesDir der App (Log → <filesDir>/pokehub.log, Runs → <filesDir>/runs)
void setup(const std::string& filesDir);

// Emu-Thread, direkt nach nds.RunFrame()
void onFrame(int instanceId, melonDS::NDS& nds);

// Nach dem Laden einer ROM: Spielcode aus dem Header merken und ins Log schreiben, Originaldaten des Spiels wählen
// (Platin, S2/W2 je Edition), Daten aus der ROM lesen (Werte, Attacken, Entwicklungen, Fundorte – auch randomisiert;
// gleiche ROM nur einmal) und das Spielmodul an die Session geben
void onRomLoaded(int instanceId, melonDS::NDS& nds);

// Steigt, wenn sich die Daten der Seiten ändern (andere ROM, Quelle umgeschaltet) – Seiten rechnen dann neu
uint64_t dataRevision();

// Datenquelle: true = aus der geladenen ROM (Standard, falls lesbar), false = Originaldaten
void setDataSource(bool fromRom);

// Steigt bei jedem neuen Live-Stand (billig, für Polling alle 250 ms – 1 s)
uint64_t liveRevision(int instanceId);

// Live-Stand als JSON (UTF-8): Seiten-JSON aus dem Kern (core/hub_views views::live, wie Hub.live am Desktop)
// plus game: { code, key, name } (geladene ROM) und data: { gameName, label, source, romAvailable, romSummary,
// revision, generation, speciesCount, spriteBase } (Daten der Seiten).
std::string liveJson(int instanceId);

// Eine Box des Live-Stands: 30 Einträge, Pokémon oder null (views::box). Ungültige Box / kein Stand → []
std::string boxJson(int instanceId, int box);

// Steigt bei jedem neuen Run-Stand (Ereignis, Tod zurückgenommen) – zum Pollen neben liveRevision
uint64_t runRevision(int instanceId);

// Run für Team- und Run-Seite: { summary: views::runSummary (Tote, Level-Cap), page: views::runPage }.
// Hängt am Run UND am Live-Stand (Cap, Story-Marker) → nach liveRevision- oder runRevision-Wechsel neu holen.
std::string runJson(int instanceId);

// Protokoll für „Verlauf“ (views::runLog, älteste zuerst). Hängt nur am Run.
std::string runLogJson(int instanceId);

// Laufender Kampf: steigt bei Beginn und Ende (core/battle) – billig, auch bei geschlossenem PokéHub pollbar
uint64_t battleRevision(int instanceId);
// Seite „Begegnungen“ (views::routes): Erstbegegnung je Ort, gesperrte Arten, Urteil über den laufenden Wildkampf.
// Hängt an Run, Live-Stand (Ort) und Kampf → nach liveRevision-, runRevision- oder battleRevision-Wechsel neu holen.
std::string routesJson(int instanceId);

// Tod von Hand zurücknehmen (Schlüssel PID-TID-SID); wirkt beim nächsten Lesevorgang, danach steigt runRevision
void reviveMon(int instanceId, const std::string& key);
// Von Hand als tot markieren (z. B. Tote von vor der App); wirkt wie reviveMon beim nächsten Lesevorgang
void markDead(int instanceId, const std::string& key);

// Nachschlage-Ansichten (Typen, Pokédex, Fangrate, Schaden): core/hub_views views::call(name, args) mit den
// Spieldaten, args als JSON-Text. Ergebnis JSON (UTF-8), bei Fehler { error }. Beliebiger Thread.
std::string viewJson(const std::string& name, const std::string& argsJson);

// ── Duo (Phase 7): core/duo_host (gleich wie Windows), Netz macht Kotlin (DuoTransport, OkHttp) ──
// Alle Eingaben kommen aus dem Duo-Thread von DuoTransport (Reihenfolge!), duoRevision/duoPageJson aus jedem Thread.

// Takt (≈ 250 ms, Unix-ms): baut bei neuem Live- oder Run-Stand die eigene Seite neu (nur wenn die Spielzeit läuft)
void duoTick(long long nowMs);
// Was Kotlin tun soll, als JSON-Liste: { k: "http", id, method, url, headers: [[Name, Wert]], body } |
// { k: "wsOpen", conn, url } | { k: "wsSend", conn, text } | { k: "wsClose", conn }
std::string duoTakeRequests();
void duoHttpDone(int id, int status, const std::string& body);   // status 0 = keine Antwort
void duoWsOpened(int conn);
void duoWsMessage(int conn, const std::string& text);
void duoWsClosed(int conn);
void duoCreate();
void duoJoin(const std::string& code);
void duoLeave();
void duoClearError();
// Steigt bei jeder sichtbaren Änderung (Status, Seiten, Partner-KP)
uint64_t duoRevision();
// Duo-Seite (views::duoPage) mit den gezeigten Spieldaten
std::string duoPageJson();
// Soul-Link-Paare (views::duoLinks, 7d): eigene Revision, steigt nur, wenn sich die Paare wirklich ändern (nicht bei
// jeder KP-Änderung des Partners); JSON „null“ ohne Session/Partner
uint64_t duoLinksRevision();
std::string duoLinksJson();
// Paar ändern (7d2): duo::linkAction(act, a, b) → Pins/Locks an den Client (wird gespeichert und geteilt).
// false = nicht erlaubt (festes Paar, unbekannt …). Aus dem Duo-Thread.
bool duoLinkAction(const std::string& act, const std::string& a, const std::string& b);
// Tod im Duo (08.12.2026): duo::fateAction(act = kill|revive, a, b) – eigene Pokémon sofort im Run, die des Partners
// als Auftrag (Shared::revives), den seine App ausführt. false = nichts zu tun. Aus dem Duo-Thread.
bool duoFateAction(const std::string& act, const std::string& a, const std::string& b);
// „Partner wählen“ für key (views::duoPick), {} = geht nicht. Beliebiger Thread.
std::string duoPickJson(const std::string& key);

} // namespace pokehub
