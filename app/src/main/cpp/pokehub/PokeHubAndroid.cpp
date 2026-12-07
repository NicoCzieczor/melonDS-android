// PokéHub Emu – Teil des melonDS-Android-Forks, GPL-3.0

#include "pokehub/PokeHubAndroid.h"

#include <memory>
#include <mutex>

#include <android/log.h>

#include "nuzlocke/core/game_data.h"
#include "nuzlocke/core/games.h"
#include "nuzlocke/core/hub_views.h"
#include "nuzlocke/core/log.h"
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

nuzlocke::Session* sessionFor(int id)
{
    return id >= 0 && id < kMaxInstances ? &g_sessions[id] : nullptr;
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

    std::lock_guard<std::mutex> lock(g_mutex);
    g_data = std::move(data);
    for (uint64_t& r : g_jsonRevision)
        r = 0;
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
    if (const auto* cart = nds.NDSCartSlot.GetCart())
        code.assign(cart->GetHeader().GameCode, 4);
    const nuzlocke::GameId game = nuzlocke::identifyGame(code);
    nuzlocke::Log::write("Spiel geladen: " + (game.key.empty() ? std::string("kein bekanntes Pokémon-Spiel") : game.nameDe)
                         + " (" + code + ")" + (game.key == "platinum" || game.key.empty() ? "" : " – PokéHub kann bisher nur Platin"));

    std::lock_guard<std::mutex> lock(g_mutex);
    g_gameCode[instanceId] = code;
    g_jsonRevision[instanceId] = 0;   // Spiel gewechselt → JSON neu bauen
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
    std::string code;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_jsonRevision[instanceId] == rev)
            return g_json[instanceId];
        data = g_data;
        code = g_gameCode[instanceId];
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
    std::unique_ptr<nuzlocke::SaveContents> contents;
    if (l.save && data && state != "none" && state != "other")
        contents = std::make_unique<nuzlocke::SaveContents>(
            nuzlocke::readSaveBlocks(*data, l.save->general.data(), l.save->storage.data()));
    nlohmann::json out = data ? nuzlocke::views::live(*data, state, l.save.get(), contents.get())
                              : nlohmann::json{{"state", state}};
    out["game"] = {{"code", code}, {"key", game.key}, {"name", game.nameDe}};
    // Welche Daten die Seiten zeigen (Kopf der Startseite „Platin · Originaldaten“). ROM-Daten kommen in 6g.
    out["data"] = {{"gameName", data ? data->gameName : std::string()}, {"label", "Originaldaten"}};

    // dump(-1, ' ', false, replace): kaputtes UTF-8 (sollte nie vorkommen) wird ersetzt statt eine Ausnahme zu werfen
    std::string json = out.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    std::lock_guard<std::mutex> lock(g_mutex);
    g_jsonRevision[instanceId] = rev;
    g_json[instanceId] = json;
    return json;
}

std::string viewJson(const std::string& name, const std::string& argsJson)
{
    std::shared_ptr<const nuzlocke::GameData> data;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        data = g_data;   // Kopie des shared_ptr: Daten bleiben gültig, auch wenn setup() sie gleichzeitig ersetzt
    }
    if (!data)
        return R"({"error":"Spieldaten noch nicht geladen"})";

    // Kaputtes JSON (sollte nie vorkommen) → leere Argumente statt Ausnahme
    nlohmann::json args = nlohmann::json::parse(argsJson, nullptr, false);
    if (args.is_discarded() || !args.is_object())
        args = nlohmann::json::object();

    try
    {
        return nuzlocke::views::call(*data, name, args).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }
    catch (const std::exception& e)
    {
        nuzlocke::Log::write("Ansicht " + name + " fehlgeschlagen: " + e.what());
        return nlohmann::json{{"error", e.what()}}.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }
}

} // namespace pokehub
