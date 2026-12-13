// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Dauerhafter Zustand eines Runs: welche Pokémon es gibt, wie sie dazukamen (Fang mit Ort, Level, Ball, Datum …) und
// ob sie leben, tot oder weg sind – dazu ein Protokoll aller Ereignisse. Aus den Ereignissen von tracker.h, aber mit
// Gedächtnis: **tot bleibt tot** (auch nach dem Pokémon-Center), ein bekanntes Pokémon ist nie ein neuer Fang.
//
// Entscheidungen (Nico, 03.12.2026): K.O. = sofort tot, von Hand zurücknehmbar (revive). Regeln nur per Gentlemen's
// Agreement → hier wird nur aufgezeichnet, nichts erzwungen.
//
// Run = Spiel + Trainer (Name, TID, SID). Der erste Stand eines Runs ist der Grundstand (keine Ereignisse). Gespeichert
// als <Name>-<TID>-<SID>.json (Zustand + letzter Abzug) und …events.jsonl (eine Zeile pro Ereignis) im Run-Ordner.
// Kein Qt, kein melonDS, keine Threads (Session ruft es im Hintergrund-Thread auf).

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "nuzlocke/core/tracker.h"

namespace nuzlocke {

class GameData;

enum class MonOrigin { Baseline, Starter, Catch, Gift, Egg };
enum class MonFate { Alive, Dead, Gone };
const char* originName(MonOrigin o);   // "baseline", "starter", "catch", "gift", "egg"
const char* fateName(MonFate f);       // "alive", "dead", "gone"

struct RunMon
{
    std::string id;
    int species = 0, firstSpecies = 0;
    std::string nick;
    int level = 0;
    MonOrigin origin = MonOrigin::Baseline;
    int met = 0, metLevel = 0, eggMet = 0, ball = 0;
    Pk4Date metDate;
    int64_t firstSeenMs = 0;            // Uhrzeit (ms seit 1970)
    long long firstSeenPlayTime = 0;    // Spielzeit (s)
    MonFate fate = MonFate::Alive;
    int64_t deathMs = 0;
    long long deathPlayTime = 0;
    int deathLevel = 0, deathSpecies = 0;
    int deathMap = -1;                  // Karte beim Tod (GameData::maps), -1 = unbekannt (von Hand, Soul Link, alte Runs)
    long long missingSince = -1;        // Spielzeit, seit der es fehlt (-1 = da); erst nach GONE_AFTER gilt es als weg
    std::string linkPartner;            // tot durch Soul Link: Schlüssel des Partners, der gestorben ist ("" = eigener Tod)
    std::string linkSpared;             // Soul-Link-Tod von Hand zurückgenommen: wegen dieses Partners nicht noch einmal
    std::string wrongEvo;               // tot, weil falsch entwickelt: Grund der Sperre der neuen Art („Dupe: Kapoera“)
    std::string wrongEvoText;           // … als Satz zum Nachlesen (WrongEvolution::text, beim Tod festgehalten)
};

// Ein Protokoll-Eintrag (auch eine Zeile in …events.jsonl)
struct RunLogEntry
{
    int64_t ms = 0;                     // Uhrzeit
    long long playTime = 0;             // Spielzeit (s)
    std::string type;                   // start, catch, gift, egg, death, revive, hatch, evolve, level, badge, gone, rewind
    std::string id;
    int species = 0;
    std::string nick;
    int level = 0;
    int from = 0;                       // evolve: alte Art; level: altes Level; start: Anzahl Pokémon; gone: 1 = war tot;
                                        // death: 1 = von Hand markiert, 2 = Soul Link (Partner gestorben),
                                        //        3 = falsch entwickelt (in eine gesperrte Art, encounters.h);
                                        // revive: 2 = Soul Link (Partner lebt wieder), 3 = vom Partner im Duo
    int met = 0, metLevel = 0, ball = 0;   // Fang/Geschenk/Ei: Ort, Level, Ball; hatch: Ort
    int bit = -1;                       // badge: Orden-Nr. im Spiel (0 Kohle … 7 Leucht, pret badges.txt)
    int badges = 0;                     // Anzahl Orden zu dem Zeitpunkt
    int map = -1;                       // Karte, auf der der Spieler stand (GameData::maps), -1 = unbekannt;
                                        // gesetzt bei Ereignissen aus dem Spiel (nicht von Hand / Soul Link)
    std::string note;                   // Erklärung zum Nachlesen (death from 3: warum falsch entwickelt)
};

// Ein Kampf gegen wilde Pokémon (für die Erstbegegnung je Ort, CLAUDE.md 10.1 – ausgewertet in encounters.h).
// Trainerkämpfe werden nicht gespeichert. Der Schlüssel eines wilden Pokémon ist schon im Kampf der spätere
// Fang-Schlüssel (battle.h).
struct RunEncounter
{
    int64_t ms = 0;                     // Uhrzeit (Kampfende)
    long long playTime = 0;             // Spielzeit (s)
    int map = -1;                       // Karte (GameData::maps)
    int loc = 0;                        // Ortsname = Fangort-Nummer – die „Route“ der Erstbegegnung
    // wild (normal, einzeln), double (zwei Wilde / mit Begleiter), static (legendär, Skript), honey (Honigbaum),
    // roamer (wandert), safari (Großmoor)
    std::string kind = "wild";
    std::string result = "unknown";     // battle::resultName: win, captured, fled, enemyFled, lose, draw, unknown
    struct Foe
    {
        std::string id;                 // Schlüssel (Pokemon::key)
        int species = 0, form = 0, level = 0;
        bool shiny = false;
    };
    std::vector<Foe> foes;
    int badges = 0;                     // Orden zu dem Zeitpunkt
};

struct RunState
{
    std::string game, name;
    int tid = 0, sid = 0;
    int64_t createdMs = 0;
    long long playTime = 0;
    std::array<bool, 8> badges{};
    std::map<std::string, RunMon> mons;
    std::vector<RunLogEntry> log;
    std::vector<RunEncounter> encounters;   // Wildkämpfe in Reihenfolge (Erstbegegnungen)
    RunSnapshot last;                   // letzter verarbeiteter Abzug (auch über Neustarts: Fänge dazwischen werden erkannt)
    bool haveLast = false;

    std::string fileStem() const;       // „Nico-13706-52857“ (nur A–Z, a–z, 0–9, -, _); nicht Platin: „black2-Nico-…“
    int countFate(MonFate f) const;
};

class RunTracker
{
public:
    // Ordner für die Run-Dateien; leer = nichts speichern (Tests). Muss vor dem ersten update gesetzt sein.
    void setStorageDir(const std::string& dir) { storage = dir; }

    // Neuer bestätigter Stand → neue Protokoll-Einträge. Anderer Trainer → dessen Run laden (oder neu anlegen).
    // Mit Spieldaten: Entwickelt sich ein Pokémon in eine gesperrte Art, ist es sofort tot (Eintrag „death“, from 3,
    // Nico 13.12.2026 – wie ein K.O. von Hand zurücknehmbar). Ohne Daten (Tests) wird das nicht geprüft.
    std::vector<RunLogEntry> update(const RunSnapshot& snap, int64_t nowMs, const GameData* data = nullptr);
    // Spielzeit läuft, ohne dass sich etwas geändert hat (fehlende Pokémon gelten nach GONE_AFTER als weg)
    std::vector<RunLogEntry> tick(long long playTime, int64_t nowMs);
    // Tod zurücknehmen → Eintrag „revive“ mit from. false = unbekannt oder nicht tot. from 0 = von Hand (bei einem
    // Soul-Link-Tod tötet dieser Partner es dann nicht noch einmal, linkSpared), 2 = automatisch, weil der Partner wieder
    // lebt, 3 = der Partner hat den Tod im Duo zurückgenommen.
    bool revive(const std::string& id, int64_t nowMs, int from = 0);
    // Als tot markieren → Eintrag „death“. linkPartner leer = von Hand (z. B. Tote aus der Zeit vor der App, die beim
    // Grundstand als lebendig übernommen wurden, from = 1); sonst Soul Link: der Partner mit diesem Schlüssel ist
    // gestorben (from = 2, Nico 08.12.2026: „Tod = Tod“). false = unbekannt oder nicht lebendig.
    bool markDead(const std::string& id, int64_t nowMs, const std::string& linkPartner = {});
    // Wildkampf zu Ende → in den Run (playTime/badges setzt der Run). false = kein Run offen.
    bool encounter(RunEncounter e);

    const RunState* state() const { return have ? &run : nullptr; }
    bool dirty() const { return changed; }
    // Run-Datei schreiben und neue Protokoll-Zeilen anhängen (nur wenn geändert). false = Schreibfehler.
    bool flush();

    static constexpr long long GONE_AFTER = 30;   // Sekunden Spielzeit (Pokémon am Cursor im PC fehlt nur kurz)

private:
    void openRun(const RunSnapshot& snap, int64_t nowMs, std::vector<RunLogEntry>& out);
    void checkGone(long long playTime, int64_t nowMs, std::vector<RunLogEntry>& out);
    RunLogEntry entry(const std::string& type, const MonSnap& m, int64_t nowMs) const;
    void add(std::vector<RunLogEntry>& out, RunLogEntry e);

    std::string storage;
    RunState run;
    bool have = false;
    bool changed = false;
    size_t logWritten = 0;              // so viele Einträge stehen schon in …events.jsonl
    int badgeCount = 0;                 // Orden beim gerade verarbeiteten Stand (für RunLogEntry::badges)
};

// Lesbare Zeile fürs Log („Gefangen: Staralili (Lv 3) auf Route 201 im Pokéball“)
std::string describeEntry(const RunLogEntry& e, const GameData& data);

// Run-Zustand als JSON (Datei) und zurück
std::string runToJson(const RunState& r);
bool runFromJson(const std::string& text, RunState& out, std::string* error = nullptr);

} // namespace nuzlocke
