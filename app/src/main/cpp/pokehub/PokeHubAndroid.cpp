// PokéHub Emu – Teil des melonDS-Android-Forks, GPL-3.0

#include "pokehub/PokeHubAndroid.h"

#include <chrono>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>

#include <android/log.h>

#include "nuzlocke/core/duo_client.h"
#include "nuzlocke/core/duo_host.h"
#include "nuzlocke/core/duo_state.h"
#include "nuzlocke/core/game_data.h"
#include "nuzlocke/core/game_module.h"
#include "nuzlocke/core/games.h"
#include "nuzlocke/core/hub_views.h"
#include "nuzlocke/core/log.h"
#include "nuzlocke/core/rom_data.h"
#include "nuzlocke/core/save_block.h"
#include "nuzlocke/core/session.h"
#include "nuzlocke/third_party/nlohmann/json.hpp"

#include "NDS.h"
#include "NDSCart.h"

namespace pokehub {

namespace {

// Eine Session pro Emulator-Instanz (melonDS Android benutzt nur ID 0). Statisch wie am Desktop: Android legt bei jedem
// Spielstart eine neue MelonInstance an, die Session (Locator, Run) soll aber die ganze App-Laufzeit überleben – so
// kann Kotlin jederzeit fragen, ohne dass etwas Gelöschtes im Weg liegt.
constexpr int kMaxInstances = 4;
nuzlocke::Session g_sessions[kMaxInstances];

std::mutex g_mutex;   // schützt alles darunter
std::shared_ptr<const nuzlocke::GameData> g_data;   // Original-Spieldaten (pt-original.json)
std::string g_gameCode[kMaxInstances];              // Spielcode der geladenen ROM, z. B. "CPUD"
uint64_t g_jsonRevision[kMaxInstances] = {};         // liveJson-Zwischenspeicher: für welchen Stand …
std::string g_json[kMaxInstances];                  // … und welche Daten er gebaut wurde
// Entschlüsselter Stand zu g_json (Boxen, Run-Ansichten brauchen ihn) und ein Zähler, der bei jedem Neubau steigt
// (auch wenn nur das Spiel gewechselt hat und die Revision gleich bleibt) – daran hängt der runJson-Zwischenspeicher
std::shared_ptr<const nuzlocke::SaveContents> g_contents[kMaxInstances];
uint64_t g_liveBuild[kMaxInstances] = {};
uint64_t g_runBuild[kMaxInstances] = {};      // runJson-Zwischenspeicher: gebaut mit Live-Stand Nr. …
uint64_t g_runRevision[kMaxInstances] = {};   // … und Run-Stand (+1, 0 = nichts zwischengespeichert)
std::string g_runJson[kMaxInstances];
uint64_t g_logRevision[kMaxInstances] = {};   // runLogJson-Zwischenspeicher (+1, 0 = nichts)
// routesJson-Zwischenspeicher: Run-Stand (+1, 0 = nichts), Live-Stand Nr., Kampf-Revision
uint64_t g_routesRun[kMaxInstances] = {}, g_routesBuild[kMaxInstances] = {}, g_routesBattle[kMaxInstances] = {};
uint64_t g_routesDuo[kMaxInstances] = {};     // … und Duo-Revision (Sperren des Soul-Link-Partners)
std::string g_routesJson[kMaxInstances];
std::string g_logJson[kMaxInstances];

// Daten aus der geladenen ROM (Platin, auch randomisiert) – wie Windows (desktop/PokeHubData romData). Dieselbe ROM
// (Fingerabdruck der gelesenen Dateien) wird nur einmal gelesen. Gezeigt werden sie, solange g_useRom an ist.
std::shared_ptr<const nuzlocke::GameData> g_romData;
std::string g_romSummary;                     // „bei 490 Pokémon die Fundorte, …“, leer = wie das Original
uint64_t g_romPrint = 0;
bool g_useRom = true;                         // Standard „Aus dem Spiel“; Kotlin setzt beim Start die gespeicherte Wahl
uint64_t g_dataRevision = 1;                  // steigt, wenn sich die gezeigten Daten ändern (Seiten rechnen neu)

// Duo (Phase 7): ein Host für die ganze App (core/duo_host, gleich wie Windows; hat seinen eigenen Mutex – Netz-
// Antworten warten nie auf Seiten-JSON). Hier nur der Zeiger, angelegt in setup. Die eigene Seite kommt aus Session 0
// (melonDS Android hat nur eine Instanz).
std::shared_ptr<nuzlocke::duo::Host> g_duo;

std::shared_ptr<nuzlocke::duo::Host> duoHost()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_duo;
}

nuzlocke::Session* sessionFor(int id)
{
    return id >= 0 && id < kMaxInstances ? &g_sessions[id] : nullptr;
}

// Spielmodul für Android: bisher nur Platin. Den Kern gibt es auch für Schwarz 2 / Weiß 2 (Desktop, S2/W2 Phase 5),
// die App lädt aber nur die Platin-Daten – S2/W2 kommt auf Android in S2/W2 Phase 8. Bis dahin „nicht unterstützt“.
const nuzlocke::GameModule* androidModule(const std::string& code)
{
    const nuzlocke::GameModule* m = code.empty() ? nullptr : nuzlocke::moduleForCode(code);
    return m && m->key() == "platinum" ? m : nullptr;
}

// Die Daten, die die Seiten zeigen (nur mit g_mutex aufrufen)
std::shared_ptr<const nuzlocke::GameData> shownDataLocked()
{
    return g_useRom && g_romData ? g_romData : g_data;
}

// Gezeigte Daten haben sich geändert → alle Zwischenspeicher neu bauen (nur mit g_mutex aufrufen)
void dataChangedLocked()
{
    g_dataRevision++;
    for (int i = 0; i < kMaxInstances; i++)
        g_jsonRevision[i] = g_runRevision[i] = g_logRevision[i] = g_routesRun[i] = 0;
}

// Kurzfassung, was die ROM anders macht – gleicher Text wie am Desktop (desktop/PokeHubData.cpp romData)
std::string romSummary(const nuzlocke::RomDataReport& rep)
{
    std::vector<std::string> parts;
    auto count = [](int n) { return "bei " + std::to_string(n) + " Pokémon die "; };
    if (rep.speciesChanged) parts.push_back(count(rep.speciesChanged) + "Werte, Typen oder Fähigkeiten");
    if (rep.learnsetsChanged) parts.push_back(count(rep.learnsetsChanged) + "Level-Attacken");
    if (rep.evolutionsChanged) parts.push_back(count(rep.evolutionsChanged) + "Entwicklungen");
    if (rep.wildChanged) parts.push_back(count(rep.wildChanged) + "Fundorte");
    if (rep.movesChanged) parts.push_back(std::to_string(rep.movesChanged) + " Attacken selbst (Typ, Stärke …)");
    std::string out;
    for (size_t i = 0; i < parts.size(); i++)
        out += (i ? ", " : "") + parts[i];
    return out;
}

// dump(-1, ' ', false, replace): kaputtes UTF-8 (sollte nie vorkommen) wird ersetzt statt eine Ausnahme zu werfen
std::string dump(const nlohmann::json& j)
{
    return j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// Jede Log-Zeile auch nach logcat (Filter: adb logcat -s PokeHub)
void echoToLogcat(const std::string& text)
{
    __android_log_write(ANDROID_LOG_INFO, "PokeHub", text.c_str());
}

} // namespace

void setup(const std::vector<uint8_t>& gameDataJson, const std::string& filesDir)
{
    nuzlocke::Log::setEcho(echoToLogcat);
    nuzlocke::Log::setFile(filesDir + "/pokehub.log");
    nuzlocke::Log::write("PokéHub Emu gestartet (Android)");

    std::string error;
    std::shared_ptr<const nuzlocke::GameData> data = nuzlocke::GameData::fromJson(
        std::string(gameDataJson.begin(), gameDataJson.end()), &error);
    if (!data)
        nuzlocke::Log::write("Spieldaten nicht geladen: " + (error.empty() ? std::string("keine Daten") : error));

    const std::string runs = filesDir + "/runs";
    nuzlocke::Log::write("Run-Dateien: " + runs);
    // Spieldaten für den Run je Spiel: bisher nur die Platin-Originaldaten (der Worker fragt beim Spielwechsel)
    auto provider = [](const nuzlocke::GameModule& game) -> std::shared_ptr<const nuzlocke::GameData> {
        std::lock_guard<std::mutex> lock(g_mutex);
        return g_data && g_data->game == game.key() ? g_data : nullptr;
    };
    for (nuzlocke::Session& s : g_sessions)
    {
        s.setRunDir(runs);   // erst der Ordner, dann die Daten (mit Daten fängt der Run an)
        s.setDataProvider(provider);
    }

    std::lock_guard<std::mutex> lock(g_mutex);
    // Duo: Anmeldung, Session und letzter Stand liegen in files/duo.json (privat, nur diese App)
    if (!g_duo)
        g_duo = std::make_shared<nuzlocke::duo::Host>(nuzlocke::duo::ClientConfig{
            nuzlocke::duo::HUB_SUPABASE_URL, nuzlocke::duo::HUB_SUPABASE_ANON_KEY, filesDir + "/duo.json"});
    g_data = std::move(data);
    dataChangedLocked();
}

void onFrame(int instanceId, melonDS::NDS& nds)
{
    if (nuzlocke::Session* session = sessionFor(instanceId))
        session->onFrame(nds.MainRAM, nds.MainRAMMask);
}

void onRomLoaded(int instanceId, melonDS::NDS& nds)
{
    nuzlocke::Session* session = sessionFor(instanceId);
    if (!session)
        return;
    std::string code;
    const auto* cart = nds.NDSCartSlot.GetCart();
    if (cart)
        code.assign(cart->GetHeader().GameCode, 4);
    const nuzlocke::GameId game = nuzlocke::identifyGame(code);
    // Spielmodul an die Session (nullptr = Spiel wird nicht unterstützt → sie sucht nicht)
    const nuzlocke::GameModule* module = androidModule(code);
    session->setGame(module);
    nuzlocke::Log::write("Spiel geladen: " + (game.key.empty() ? std::string("kein bekanntes Pokémon-Spiel") : game.nameDe)
                         + " (" + code + ")" + (module || game.key.empty() ? "" : " – PokéHub kann es noch nicht live lesen"));

    // Daten aus der ROM (nur für Spiele, zu denen es Originaldaten gibt – bisher Platin). Läuft im Lade-Thread, nicht im
    // Emu-Thread; dauert am Desktop ≈ 4 ms. Dieselbe ROM wie zuletzt → nichts zu tun.
    std::shared_ptr<const nuzlocke::GameData> original;
    uint64_t knownPrint = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        original = g_data;
        knownPrint = g_romData ? g_romPrint : 0;
    }
    std::shared_ptr<const nuzlocke::GameData> rom;
    std::string summary;
    uint64_t print = 0;
    const bool readable = cart && original && game.key == original->game && cart->GetROM() && cart->GetROMLength() >= 0x200;
    if (readable)
        print = nuzlocke::romDataFingerprint(cart->GetROM(), cart->GetROMLength());
    const bool same = print && print == knownPrint;
    if (print && !same)
    {
        const auto start = std::chrono::steady_clock::now();
        nuzlocke::RomDataReport rep;
        std::string error;
        rom = nuzlocke::gameDataFromRom(*original, cart->GetROM(), cart->GetROMLength(), &rep, &error);
        const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        if (!rom)
            nuzlocke::Log::write("ROM-Daten nicht gelesen: " + error);
        else
        {
            summary = romSummary(rep);
            nuzlocke::Log::write("ROM-Daten gelesen (" + rep.gameCode + ", " + std::to_string(ms) + " ms): "
                                 + (summary.empty() ? "wie das Original" : summary));
        }
    }

    std::lock_guard<std::mutex> lock(g_mutex);
    g_gameCode[instanceId] = code;
    g_jsonRevision[instanceId] = 0;   // Spiel gewechselt → JSON neu bauen
    // Andere ROM (oder ein Spiel ohne lesbare Daten) → neue bzw. keine ROM-Daten
    if (!same && (rom || g_romData))
    {
        g_romData = std::move(rom);
        g_romSummary = g_romData ? summary : std::string();
        g_romPrint = g_romData ? print : 0;
        dataChangedLocked();
    }
}

uint64_t dataRevision()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_dataRevision;
}

void setDataSource(bool fromRom)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_useRom == fromRom)
        return;
    g_useRom = fromRom;
    nuzlocke::Log::write(std::string("Datenquelle: ") + (fromRom ? "Spiel (ROM)" : "Original"));
    if (g_romData)   // die gezeigten Daten ändern sich nur, wenn es ROM-Daten gibt
        dataChangedLocked();
}

uint64_t liveRevision(int instanceId)
{
    nuzlocke::Session* session = sessionFor(instanceId);
    return session ? session->liveRevision() : 0;
}

std::string liveJson(int instanceId)
{
    nuzlocke::Session* session = sessionFor(instanceId);
    if (!session)
        return "{}";

    // Revision vor live() lesen: Kommt dazwischen ein neuer Stand, ist die gemerkte Revision eher zu alt (→ nächster
    // Aufruf baut neu) als zu neu (→ neuer Stand würde verschluckt).
    const uint64_t rev = session->liveRevision() + 1;   // +1: 0 heißt „nichts zwischengespeichert“
    std::shared_ptr<const nuzlocke::GameData> data;
    std::string code, summary;
    bool romAvailable = false, useRom = false;
    uint64_t dataRev = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_jsonRevision[instanceId] == rev)
            return g_json[instanceId];
        data = shownDataLocked();
        code = g_gameCode[instanceId];
        romAvailable = g_romData != nullptr;
        useRom = g_useRom;
        summary = g_romSummary;
        dataRev = g_dataRevision;
    }

    const nuzlocke::Session::Live l = session->live();
    const nuzlocke::GameId game = nuzlocke::identifyGame(code);

    // Zustände wie am Desktop (PokeHubBridge::refreshLive): none = keine ROM geladen, other = Spiel ohne Modul,
    // search = noch nie gefunden, live, lost = war da, ist weg (letzter Stand bleibt)
    std::string state;
    if (code.empty())
        state = "none";
    else if (!androidModule(code))
        state = "other";
    else
        state = l.status.state == nuzlocke::LiveState::Live ? "live"
              : l.status.state == nuzlocke::LiveState::Lost ? "lost" : "search";

    // Seiten-JSON aus dem Kern (core/hub_views, gleich wie am Desktop) + das geladene Spiel
    std::shared_ptr<const nuzlocke::SaveContents> contents;
    if (l.save && data && state != "none" && state != "other")
        contents = std::make_shared<const nuzlocke::SaveContents>(
            nuzlocke::readLive(*data, *l.save));
    nlohmann::json out = data ? nuzlocke::views::live(*data, state, l.save.get(), contents.get())
                              : nlohmann::json{{"state", state}};
    out["game"] = {{"code", code}, {"key", game.key}, {"name", game.nameDe}};
    // Welche Daten die Seiten zeigen (Kopf der Startseite „Platin · Daten aus dem Spiel“, Karte „Daten“) – wie Desktop
    // Hub.gameName/dataLabel/dataSource/romAvailable/romSummary. revision steigt bei jedem Wechsel (Seiten rechnen neu).
    out["data"] = {
        {"gameName", data ? data->gameName : std::string()},
        {"label", useRom && romAvailable ? "Daten aus dem Spiel" : "Originaldaten"},
        {"source", useRom ? "rom" : "original"},
        {"romAvailable", romAvailable},
        {"romSummary", summary},
        {"revision", dataRev},
    };

    std::string json = dump(out);
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_dataRevision != dataRev)
        return json;   // Daten inzwischen gewechselt → nicht zwischenspeichern, der nächste Aufruf baut neu
    g_jsonRevision[instanceId] = rev;
    g_json[instanceId] = json;
    g_contents[instanceId] = std::move(contents);
    g_liveBuild[instanceId]++;
    return json;
}

std::string boxJson(int instanceId, int box)
{
    if (!sessionFor(instanceId))
        return "[]";
    liveJson(instanceId);   // bringt den entschlüsselten Stand auf den neuesten Stand (billig, wenn nichts neu ist)
    std::shared_ptr<const nuzlocke::GameData> data;
    std::shared_ptr<const nuzlocke::SaveContents> contents;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        data = shownDataLocked();
        contents = g_contents[instanceId];
    }
    return data ? dump(nuzlocke::views::box(*data, contents.get(), box)) : "[]";
}

uint64_t runRevision(int instanceId)
{
    nuzlocke::Session* session = sessionFor(instanceId);
    return session ? session->runRevision() : 0;
}

std::string runJson(int instanceId)
{
    nuzlocke::Session* session = sessionFor(instanceId);
    if (!session)
        return "{}";
    liveJson(instanceId);
    // Revision vor run() lesen (wie bei liveJson): lieber einmal zu oft neu bauen als einen Stand verschlucken
    const uint64_t rev = session->runRevision() + 1;
    std::shared_ptr<const nuzlocke::GameData> data;
    std::shared_ptr<const nuzlocke::SaveContents> contents;
    uint64_t build = 0, dataRev = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        build = g_liveBuild[instanceId];
        if (g_runRevision[instanceId] == rev && g_runBuild[instanceId] == build)
            return g_runJson[instanceId];
        data = shownDataLocked();
        contents = g_contents[instanceId];
        dataRev = g_dataRevision;
    }
    if (!data)
        return "{}";

    const std::shared_ptr<const nuzlocke::RunState> run = session->run();
    const nlohmann::json out = {
        {"summary", nuzlocke::views::runSummary(*data, run.get(), contents.get())},
        {"page", nuzlocke::views::runPage(*data, run.get(), contents.get())},
    };
    std::string json = dump(out);
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_dataRevision != dataRev)
        return json;
    g_runRevision[instanceId] = rev;
    g_runBuild[instanceId] = build;
    g_runJson[instanceId] = json;
    return json;
}

std::string runLogJson(int instanceId)
{
    nuzlocke::Session* session = sessionFor(instanceId);
    if (!session)
        return "[]";
    const uint64_t rev = session->runRevision() + 1;
    std::shared_ptr<const nuzlocke::GameData> data;
    uint64_t dataRev = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_logRevision[instanceId] == rev)
            return g_logJson[instanceId];
        data = shownDataLocked();
        dataRev = g_dataRevision;
    }
    if (!data)
        return "[]";

    const std::shared_ptr<const nuzlocke::RunState> run = session->run();
    std::string json = dump(nuzlocke::views::runLog(*data, run.get()));
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_dataRevision != dataRev)
        return json;
    g_logRevision[instanceId] = rev;
    g_logJson[instanceId] = json;
    return json;
}

uint64_t battleRevision(int instanceId)
{
    nuzlocke::Session* session = sessionFor(instanceId);
    return session ? session->battleRevision() : 0;
}

std::string routesJson(int instanceId)
{
    nuzlocke::Session* session = sessionFor(instanceId);
    if (!session)
        return "{}";
    liveJson(instanceId);
    // Revisionen vor run()/battle() lesen: lieber einmal zu oft neu bauen als einen Stand verschlucken
    const uint64_t rev = session->runRevision() + 1;
    const uint64_t battleRev = session->battleRevision();
    // Soul Link: Sperren des Partners gelten mit (10.1) – eigene Sperre des Duo-Hosts, nie unter g_mutex holen
    const std::shared_ptr<nuzlocke::duo::Host> host = duoHost();
    const nuzlocke::duo::Host::PartnerBlocks partner = host ? host->partnerBlocks() : nuzlocke::duo::Host::PartnerBlocks();
    std::shared_ptr<const nuzlocke::GameData> data;
    std::shared_ptr<const nuzlocke::SaveContents> contents;
    uint64_t build = 0, dataRev = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        build = g_liveBuild[instanceId];
        if (g_routesRun[instanceId] == rev && g_routesBuild[instanceId] == build && g_routesBattle[instanceId] == battleRev
            && g_routesDuo[instanceId] == partner.revision + 1)
            return g_routesJson[instanceId];
        data = shownDataLocked();
        contents = g_contents[instanceId];
        dataRev = g_dataRevision;
    }
    if (!data)
        return "{}";

    const std::shared_ptr<const nuzlocke::RunState> run = session->run();
    const std::shared_ptr<const nuzlocke::LiveBattle> battle = session->battle();
    std::string json = dump(nuzlocke::views::routes(*data, run.get(), contents.get(), battle.get(), &partner.blocked, partner.name));
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_dataRevision != dataRev)
        return json;
    g_routesRun[instanceId] = rev;
    g_routesBuild[instanceId] = build;
    g_routesBattle[instanceId] = battleRev;
    g_routesDuo[instanceId] = partner.revision + 1;
    g_routesJson[instanceId] = json;
    return json;
}

void reviveMon(int instanceId, const std::string& key)
{
    if (nuzlocke::Session* session = sessionFor(instanceId))
        session->reviveMon(key);
}

void markDead(int instanceId, const std::string& key)
{
    if (nuzlocke::Session* session = sessionFor(instanceId))
        session->markDead(key);
}

std::string viewJson(const std::string& name, const std::string& argsJson)
{
    std::shared_ptr<const nuzlocke::GameData> data;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        data = shownDataLocked();   // Kopie des shared_ptr: bleibt gültig, auch wenn die Daten gleichzeitig wechseln
    }
    if (!data)
        return R"({"error":"Spieldaten noch nicht geladen"})";

    // Kaputtes JSON (sollte nie vorkommen) → leere Argumente statt Ausnahme
    nlohmann::json args = nlohmann::json::parse(argsJson, nullptr, false);
    if (args.is_discarded() || !args.is_object())
        args = nlohmann::json::object();

    try
    {
        return dump(nuzlocke::views::call(*data, name, args));
    }
    catch (const std::exception& e)
    {
        nuzlocke::Log::write("Ansicht " + name + " fehlgeschlagen: " + e.what());
        return dump(nlohmann::json{{"error", e.what()}});
    }
}

// ── Duo ─────────────────────────────────────────────────────────────────────────────────────────────────────────
// Die ganze Logik steckt im Kern (core/duo_host, gleich wie Windows) – hier nur Weiterreichen und JSON als Text.

namespace {

// Daten, wie sie die Seiten zeigen (Original oder aus der ROM), und deren Revision
std::pair<std::shared_ptr<const nuzlocke::GameData>, uint64_t> shownData()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return {shownDataLocked(), g_dataRevision};
}

} // namespace

void duoTick(long long nowMs)
{
    std::shared_ptr<nuzlocke::duo::Host> host;
    std::shared_ptr<const nuzlocke::GameData> data;
    std::string code;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        host = g_duo;
        data = g_data;   // Original-Daten wie der Run-Worker (Seite enthält nur Nummern, keine Namen)
        code = g_gameCode[0];
    }
    if (host)
        host->tick(nowMs, &g_sessions[0], data.get(), code);   // melonDS Android hat nur Instanz 0
}

std::string duoTakeRequests()
{
    const std::shared_ptr<nuzlocke::duo::Host> host = duoHost();
    std::vector<nuzlocke::duo::Request> requests;
    if (host)
        requests = host->takeRequests();
    nlohmann::json out = nlohmann::json::array();
    for (const nuzlocke::duo::Request& r : requests)
    {
        using Kind = nuzlocke::duo::Request::Kind;
        switch (r.kind)
        {
        case Kind::Http:
            out.push_back({{"k", "http"}, {"id", r.id}, {"method", r.method}, {"url", r.url}, {"headers", r.headers}, {"body", r.body}});
            break;
        case Kind::WsOpen:
            out.push_back({{"k", "wsOpen"}, {"conn", r.id}, {"url", r.url}});
            break;
        case Kind::WsSend:
            out.push_back({{"k", "wsSend"}, {"conn", r.id}, {"text", r.body}});
            break;
        case Kind::WsClose:
            out.push_back({{"k", "wsClose"}, {"conn", r.id}});
            break;
        }
    }
    return dump(out);
}

// Eingaben an den Host – alle gleich gebaut
#define POKEHUB_DUO_CALL(expr)                                              \
    do {                                                                    \
        if (const std::shared_ptr<nuzlocke::duo::Host> host = duoHost())   \
            host->expr;                                                     \
    } while (false)

void duoHttpDone(int id, int status, const std::string& body) { POKEHUB_DUO_CALL(httpDone(id, status, body)); }
void duoWsOpened(int conn) { POKEHUB_DUO_CALL(wsOpened(conn)); }
void duoWsMessage(int conn, const std::string& text) { POKEHUB_DUO_CALL(wsMessage(conn, text)); }
void duoWsClosed(int conn) { POKEHUB_DUO_CALL(wsClosed(conn)); }
void duoCreate() { POKEHUB_DUO_CALL(create()); }
void duoJoin(const std::string& code) { POKEHUB_DUO_CALL(join(code)); }
void duoLeave() { POKEHUB_DUO_CALL(leave()); }
void duoClearError() { POKEHUB_DUO_CALL(clearError()); }

#undef POKEHUB_DUO_CALL

uint64_t duoRevision()
{
    const std::shared_ptr<nuzlocke::duo::Host> host = duoHost();
    return host ? host->revision() : 0;
}

std::string duoPageJson()
{
    const std::shared_ptr<nuzlocke::duo::Host> host = duoHost();
    const auto [data, dataRev] = shownData();
    if (!host || !data)
        return "{}";
    return dump(host->page(*data, dataRev));
}

uint64_t duoLinksRevision()
{
    const std::shared_ptr<nuzlocke::duo::Host> host = duoHost();
    const auto [data, dataRev] = shownData();
    if (!host || !data)
        return 0;
    return host->linksRevision(*data, dataRev);
}

std::string duoLinksJson()
{
    const std::shared_ptr<nuzlocke::duo::Host> host = duoHost();
    const auto [data, dataRev] = shownData();
    if (!host || !data)
        return "null";
    return dump(host->links(*data, dataRev));
}

bool duoLinkAction(const std::string& act, const std::string& a, const std::string& b)
{
    const std::shared_ptr<nuzlocke::duo::Host> host = duoHost();
    return host && host->linkAction(act, a, b);
}

bool duoFateAction(const std::string& act, const std::string& a, const std::string& b)
{
    const std::shared_ptr<nuzlocke::duo::Host> host = duoHost();
    return host && host->fateAction(act, a, b, &g_sessions[0]);
}

std::string duoPickJson(const std::string& key)
{
    const std::shared_ptr<nuzlocke::duo::Host> host = duoHost();
    const auto [data, dataRev] = shownData();
    (void)dataRev;
    if (!host || !data)
        return "{}";
    return dump(host->pick(*data, key));
}

} // namespace pokehub
