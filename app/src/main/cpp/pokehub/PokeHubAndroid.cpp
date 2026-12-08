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
#include "nuzlocke/core/duo_state.h"
#include "nuzlocke/core/game_data.h"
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
std::string g_logJson[kMaxInstances];

// Daten aus der geladenen ROM (Platin, auch randomisiert) – wie Windows (desktop/PokeHubData romData). Dieselbe ROM
// (Fingerabdruck der gelesenen Dateien) wird nur einmal gelesen. Gezeigt werden sie, solange g_useRom an ist.
std::shared_ptr<const nuzlocke::GameData> g_romData;
std::string g_romSummary;                     // „bei 490 Pokémon die Fundorte, …“, leer = wie das Original
uint64_t g_romPrint = 0;
bool g_useRom = true;                         // Standard „Aus dem Spiel“; Kotlin setzt beim Start die gespeicherte Wahl
uint64_t g_dataRevision = 1;                  // steigt, wenn sich die gezeigten Daten ändern (Seiten rechnen neu)

// Duo (Phase 7c): ein Client für die ganze App (eigener Mutex – Netz-Antworten sollen nie auf Seiten-JSON warten).
// Die eigene Seite kommt aus Session 0 (melonDS Android hat nur eine Instanz).
std::mutex g_duoMutex;                        // schützt alles darunter
std::unique_ptr<nuzlocke::duo::Client> g_duo;
uint64_t g_duoLiveSeen = 0, g_duoRunSeen = 0; // Live-/Run-Stand, aus dem die eigene Seite zuletzt gebaut wurde
uint64_t g_duoPageRevision = 0;               // duoPageJson-Zwischenspeicher: Client-Revision …
uint64_t g_duoPageDataRevision = 0;           // … und Daten-Revision, für die er gebaut wurde
std::string g_duoPageJson;
uint64_t g_duoLinksSeen = 0;                  // Soul-Link-Paare (7d): Client- und Daten-Revision, für die sie zuletzt
uint64_t g_duoLinksSeenData = 0;              // gebaut wurden …
uint64_t g_duoLinksRevision = 0;              // … und eine eigene Revision, die nur bei anderem Ergebnis steigt
std::string g_duoLinksJson = "null";

// Soul-Link-Tod (Tod = Tod, 08.12.2026) – nur im Duo-Thread (duoTick) benutzt, deshalb ohne Sperre
uint64_t g_fatesClientSeen = 0, g_fatesRunSeen = 0;   // Stand, für den zuletzt geprüft wurde
std::map<std::string, long long> g_fatesQueued;       // Schlüssel → wann eingereiht (nicht doppelt, bis der Run es hat)

nuzlocke::Session* sessionFor(int id)
{
    return id >= 0 && id < kMaxInstances ? &g_sessions[id] : nullptr;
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
        g_jsonRevision[i] = g_runRevision[i] = g_logRevision[i] = 0;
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
    for (nuzlocke::Session& s : g_sessions)
    {
        s.setRunDir(runs);   // erst der Ordner, dann die Daten (mit Daten fängt der Run an)
        if (data)
            s.setGameData(data);
    }

    {
        // Duo: Anmeldung, Session und letzter Stand liegen in files/duo.json (privat, nur diese App)
        std::lock_guard<std::mutex> lock(g_duoMutex);
        if (!g_duo)
            g_duo = std::make_unique<nuzlocke::duo::Client>(nuzlocke::duo::ClientConfig{
                nuzlocke::duo::HUB_SUPABASE_URL, nuzlocke::duo::HUB_SUPABASE_ANON_KEY, filesDir + "/duo.json"});
    }

    std::lock_guard<std::mutex> lock(g_mutex);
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
    if (!sessionFor(instanceId))
        return;
    std::string code;
    const auto* cart = nds.NDSCartSlot.GetCart();
    if (cart)
        code.assign(cart->GetHeader().GameCode, 4);
    const nuzlocke::GameId game = nuzlocke::identifyGame(code);
    nuzlocke::Log::write("Spiel geladen: " + (game.key.empty() ? std::string("kein bekanntes Pokémon-Spiel") : game.nameDe)
                         + " (" + code + ")" + (game.key == "platinum" || game.key.empty() ? "" : " – PokéHub kann bisher nur Platin"));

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

    // Zustände wie am Desktop (PokeHubBridge::refreshLive): none = keine ROM geladen, other = kein Platin,
    // search = noch nie gefunden, live, lost = war da, ist weg (letzter Stand bleibt)
    std::string state;
    if (code.empty())
        state = "none";
    else if (game.key != "platinum")
        state = "other";
    else
        state = l.status.state == nuzlocke::LiveState::Live ? "live"
              : l.status.state == nuzlocke::LiveState::Lost ? "lost" : "search";

    // Seiten-JSON aus dem Kern (core/hub_views, gleich wie am Desktop) + das geladene Spiel
    std::shared_ptr<const nuzlocke::SaveContents> contents;
    if (l.save && data && state != "none" && state != "other")
        contents = std::make_shared<const nuzlocke::SaveContents>(
            nuzlocke::readSaveBlocks(*data, l.save->general.data(), l.save->storage.data()));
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

namespace {

// Stirbt im Duo ein Pokémon, stirbt sein Partner mit – ohne Bestätigen (Nico, 08.12.2026). Jede App trägt das für ihr
// eigenes Pokémon in ihren Run ein (Team-Seite, Friedhof, Verlauf); lebt der Partner wieder, lebt es wieder mit.
// Was zu tun ist, entscheidet der Kern (duo::soulLinkFates), hier wird es nur in die Run-Warteschlange gegeben.
void soulLinkTick(nuzlocke::Session& session, long long nowMs)
{
    const uint64_t runRev = session.runRevision();
    nuzlocke::duo::Shared shared;
    int slot = 0;
    {
        std::lock_guard<std::mutex> lock(g_duoMutex);
        if (!g_duo || !g_duo->inSession())
            return;
        const uint64_t rev = g_duo->revision();
        if (rev == g_fatesClientSeen && runRev == g_fatesRunSeen)
            return;
        g_fatesClientSeen = rev;
        g_fatesRunSeen = runRev;
        slot = g_duo->mySlot();
        shared = g_duo->shared();
    }
    const std::shared_ptr<const nuzlocke::RunState> run = session.run();
    if (!run)
        return;
    for (auto it = g_fatesQueued.begin(); it != g_fatesQueued.end();)
        it = nowMs - it->second > 10000 ? g_fatesQueued.erase(it) : std::next(it);

    const nuzlocke::duo::LinkFates f = nuzlocke::duo::soulLinkFates(shared, slot, *run);
    for (const auto& [key, partner] : f.kill)
        if (g_fatesQueued.emplace(key, nowMs).second)
            session.soulLinkDeath(key, partner);
    for (const std::string& key : f.revive)
        if (g_fatesQueued.emplace(key, nowMs).second)
            session.soulLinkRevive(key, 2);
    for (const std::string& key : f.reviveAsked)   // der Partner hat den Tod im Duo zurückgenommen
        if (g_fatesQueued.emplace(key, nowMs).second)
            session.soulLinkRevive(key, 3);
}

} // namespace

void duoTick(long long nowMs)
{
    // Eigene Seite neu bauen, wenn es einen neuen Live- oder Run-Stand gibt – nur aus der laufenden Spielstand-Kopie
    // (Spielzeit läuft; nie der Ladepuffer auf dem Titelbild, der kann alte Boxen haben, CLAUDE.md 12)
    nuzlocke::Session& session = g_sessions[0];
    const uint64_t liveRev = session.liveRevision();
    const uint64_t runRev = session.runRevision();
    bool unchanged = false;
    {
        std::lock_guard<std::mutex> lock(g_duoMutex);
        if (!g_duo)
            return;
        unchanged = liveRev == g_duoLiveSeen && runRev == g_duoRunSeen;
        if (unchanged)
            g_duo->tick(nowMs);
        g_duoLiveSeen = liveRev;
        g_duoRunSeen = runRev;
    }
    if (unchanged)
    {
        soulLinkTick(session, nowMs);   // erst nach dem Freigeben – sperrt g_duoMutex selbst (nicht rekursiv!)
        return;
    }

    std::shared_ptr<const nuzlocke::GameData> data;
    std::string code;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        data = g_data;   // Original-Daten wie der Run-Worker (Seite enthält nur Nummern, keine Namen)
        code = g_gameCode[0];
    }
    std::optional<nuzlocke::duo::Side> side;
    bool battle = false;
    const nuzlocke::Session::Live l = session.live();
    if (data && l.save && l.status.state == nuzlocke::LiveState::Live && l.status.ticking
        && nuzlocke::identifyGame(code).key == "platinum")
    {
        const nuzlocke::SaveContents contents =
            nuzlocke::readSaveBlocks(*data, l.save->general.data(), l.save->storage.data());
        side = nuzlocke::duo::buildSide(contents, session.run().get());
        for (bool b : l.save->partyFromBattle)
            battle = battle || b;
    }

    {
        std::lock_guard<std::mutex> lock(g_duoMutex);
        if (side)
            g_duo->setMySide(*side, battle);
        g_duo->tick(nowMs);
    }
    soulLinkTick(session, nowMs);
}

std::string duoTakeRequests()
{
    std::vector<nuzlocke::duo::Request> requests;
    {
        std::lock_guard<std::mutex> lock(g_duoMutex);
        if (g_duo)
            requests = g_duo->takeRequests();
    }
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

// Eingaben an den Client – alle gleich gebaut: sperren, weiterreichen
#define POKEHUB_DUO_CALL(expr)                          \
    do {                                                \
        std::lock_guard<std::mutex> lock(g_duoMutex);   \
        if (g_duo)                                      \
            g_duo->expr;                                \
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
    std::lock_guard<std::mutex> lock(g_duoMutex);
    return g_duo ? g_duo->revision() : 0;
}

std::string duoPageJson()
{
    std::shared_ptr<const nuzlocke::GameData> data;
    uint64_t dataRev = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        data = shownDataLocked();
        dataRev = g_dataRevision;
    }
    if (!data)
        return "{}";

    // Aus dem Client nur kopieren (unter dem Duo-Mutex), das JSON danach ohne Sperre bauen
    nlohmann::json status;
    nuzlocke::duo::Shared shared;
    std::optional<nuzlocke::duo::LiveTeam> partnerLive;
    int slot = 0;
    uint64_t rev = 0;
    {
        std::lock_guard<std::mutex> lock(g_duoMutex);
        if (!g_duo)
            return "{}";
        rev = g_duo->revision();
        if (rev == g_duoPageRevision && dataRev == g_duoPageDataRevision)
            return g_duoPageJson;
        status = g_duo->status();
        slot = g_duo->inSession() ? g_duo->mySlot() : 0;
        if (slot)
            shared = g_duo->shared();
        if (g_duo->partnerOnline())   // KP aus dem Broadcast nur, solange der Partner da ist
            partnerLive = g_duo->partnerLive();
    }
    std::string json = dump(nuzlocke::views::duoPage(*data, status, shared, slot, partnerLive ? &*partnerLive : nullptr));
    std::lock_guard<std::mutex> lock(g_duoMutex);
    g_duoPageRevision = rev;
    g_duoPageDataRevision = dataRev;
    g_duoPageJson = json;
    return json;
}

uint64_t duoLinksRevision()
{
    std::shared_ptr<const nuzlocke::GameData> data;
    uint64_t dataRev = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        data = shownDataLocked();
        dataRev = g_dataRevision;
    }
    nuzlocke::duo::Shared shared;
    int slot = 0;
    uint64_t rev = 0;
    {
        std::lock_guard<std::mutex> lock(g_duoMutex);
        if (!g_duo || !data)
            return g_duoLinksRevision;
        rev = g_duo->revision();
        if (rev == g_duoLinksSeen && dataRev == g_duoLinksSeenData)
            return g_duoLinksRevision;
        slot = g_duo->inSession() ? g_duo->mySlot() : 0;
        if (slot)
            shared = g_duo->shared();
    }
    // Die Client-Revision steigt auch bei jeder KP-Änderung des Partners (Broadcast) – die Paare hängen daran nicht.
    // Deshalb vergleichen: Kotlin liest und zeichnet nur bei echten Änderungen neu.
    std::string json = dump(nuzlocke::views::duoLinks(*data, shared, slot));
    std::lock_guard<std::mutex> lock(g_duoMutex);
    g_duoLinksSeen = rev;
    g_duoLinksSeenData = dataRev;
    if (json != g_duoLinksJson)
    {
        g_duoLinksJson = std::move(json);
        g_duoLinksRevision++;
    }
    return g_duoLinksRevision;
}

std::string duoLinksJson()
{
    duoLinksRevision();
    std::lock_guard<std::mutex> lock(g_duoMutex);
    return g_duoLinksJson;
}

bool duoLinkAction(const std::string& act, const std::string& a, const std::string& b)
{
    std::lock_guard<std::mutex> lock(g_duoMutex);
    if (!g_duo || !g_duo->inSession())
        return false;
    const auto edit = nuzlocke::duo::linkAction(g_duo->shared(), act, a, b);
    if (!edit)
    {
        nuzlocke::Log::write("Paar ändern nicht erlaubt: " + act + " " + a + (b.empty() ? "" : " " + b));
        return false;
    }
    g_duo->setPins(edit->pins, edit->locks);
    return true;
}

bool duoFateAction(const std::string& act, const std::string& a, const std::string& b)
{
    std::optional<nuzlocke::duo::FateEdit> edit;
    {
        std::lock_guard<std::mutex> lock(g_duoMutex);
        if (!g_duo || !g_duo->inSession())
            return false;
        edit = nuzlocke::duo::fateAction(g_duo->shared(), g_duo->mySlot(), act, a, b);
        if (!edit)
        {
            nuzlocke::Log::write("Tod im Duo – nichts zu tun: " + act + " " + a + (b.empty() ? "" : " " + b));
            return false;
        }
        if (!edit->revives.empty())
            g_duo->requestRevives(edit->revives);
    }
    // Eigene Pokémon über die Run-Warteschlange (wie auf der Team-Seite) – außerhalb der Duo-Sperre
    nuzlocke::Session& session = g_sessions[0];
    for (const std::string& key : edit->killOwn)
        session.markDead(key);
    for (const std::string& key : edit->reviveOwn)
        session.reviveMon(key);
    return true;
}

std::string duoPickJson(const std::string& key)
{
    std::shared_ptr<const nuzlocke::GameData> data;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        data = shownDataLocked();
    }
    nuzlocke::duo::Shared shared;
    int slot = 0;
    {
        std::lock_guard<std::mutex> lock(g_duoMutex);
        if (!g_duo || !data || !g_duo->inSession())
            return "{}";
        slot = g_duo->mySlot();
        shared = g_duo->shared();
    }
    return dump(nuzlocke::views::duoPick(*data, shared, slot, key));
}

} // namespace pokehub
