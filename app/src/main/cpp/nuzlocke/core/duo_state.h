// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Duo (Phase 7): der gemeinsame Stand zweier Spieler in der Supabase-Tabelle duo_sessions.state (CLAUDE.md 10).
// Eigenes Format (Nico, 07.12.2026) – nicht das der Website (Duo/shared-state.js); die Website würde unsere Felder
// beim Speichern wegwerfen, deshalb erkennt sharedFromJson Website-Sessions und lehnt sie ab.
//
//   { app: "pokehub-emu", v: 1, lastWriter, sides: { "1": Seite, "2": Seite }, pins: { Schlüssel: Partner | null | "x" },
//     locks: [Paar-Kennung] }
//
// Jede App schreibt nur ihre eigene Seite (und Pins/Locks, wenn ihr Spieler etwas verknüpft). Eine Seite entsteht aus
// dem Live-Spielstand und dem Run (Schicksal: tot bleibt tot). Was von außen kommt, wird geprüft (sideFromJson).
// KP im Kampf laufen nicht über diesen Stand, sondern als Broadcast (duo_client, Schritt 7b).
// Kein Qt, kein melonDS, keine Threads.

#pragma once

#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "nuzlocke/core/pk4.h"
#include "nuzlocke/core/soul_link.h"
#include "nuzlocke/third_party/nlohmann/json.hpp"

namespace nuzlocke {

struct RunState;
struct SaveContents;

namespace duo {

inline constexpr const char* APP = "pokehub-emu";
inline constexpr int VERSION = 1;
inline constexpr size_t MAX_MONS = 1000;   // 6 + 18 × 30 + 2 = 548 im Spielstand, dazu Tote/Freigelassene

struct Mon
{
    std::string key;                // Run-Kennung: Pokemon::key(), Doppelgänger „…#2“ (wie tracker.h MonSnap::id)
    int species = 0, form = 0;      // form = Form-Nummer im Spiel
    std::string nick;               // nur mit Spitzname
    int level = 0, gender = 0;      // gender 0 ♂, 1 ♀, 2 –
    bool shiny = false, egg = false, own = true;
    std::string area = "box";       // "team" | "box" | "daycare" | "none" (nicht im Spielstand: tot, freigelassen, PC-Cursor)
    int box = -1, slot = 0;
    int met = 0, metLevel = 0, eggMet = 0, ball = 0;
    Pk4Date metDate, eggDate;
    std::string fate = "alive";     // "alive" | "dead" | "gone" (aus dem Run)
    int deathLevel = 0;
    int hp = 0, maxHp = 0;
    int status = 0;                 // Status-Bits (nur Team)
};

struct Side
{
    std::string name;
    int tid = 0, sid = 0;
    std::string game = "platinum";
    long long playTime = 0;         // Sekunden
    std::array<bool, 8> badges{};
    bool champion = false;
    std::vector<Mon> mons;          // Team, Boxen, Pension (wie im Spielstand), danach nur noch aus dem Run Bekannte
};

// Eigene Seite aus dem Live-Spielstand; run = Run desselben Trainers (sonst ignoriert) oder nullptr
Side buildSide(const SaveContents& live, const RunState* run);

nlohmann::json sideToJson(const Side& s);
// Geprüft wie Hub cleanSharedState: kaputte Pokémon fallen weg, Texte mit Steuerzeichen oder zu lang werden leer.
// nullopt = keine Seite (kein Objekt, kein Trainer)
std::optional<Side> sideFromJson(const nlohmann::json& j);

// Soul-Link-Einträge einer Seite (Entry::order = Index in Side::mons). Verschwundene fehlen („Verschwunden ≠
// Verlust“: kein Link, Partner bleibt frei), Shinys werden nie automatisch verknüpft, tot = Run-Schicksal.
std::vector<soul::Entry> linkEntries(const Side& s);

struct Shared
{
    std::string lastWriter;         // Kennung des Geräts, das zuletzt geschrieben hat (eigenes Echo erkennen)
    std::array<std::optional<Side>, 2> sides;   // [0] = Platz 1, [1] = Platz 2
    soul::Pins pins;
    std::set<std::string> locks;    // fest verknüpfte Paare (soul::pairId), z. B. Shiny – nie wieder lösen
};

// Paarbildung über beide Seiten (A = Platz 1). Pins auf verschwundene Pokémon zählen nicht – der Partner wird
// wieder frei und darf automatisch verknüpft werden („Verschwunden ≠ Verlust“). Fehlt eine Seite, ist sie leer.
// Feste Paare (locks, z. B. Shiny) gelten, solange beide da sind, und schlagen jeden Pin – auch wenn beide Spieler
// gleichzeitig etwas ändern.
struct Links
{
    std::vector<soul::Entry> A, B;
    soul::Pins pins;                // die tatsächlich benutzten Pins
    soul::Result result;
    std::map<std::string, std::string> locked;   // feste Paare, die gerade gelten: Schlüssel → Partner (beide Richtungen)
};
Links computeLinks(const Shared& s);

// Paar ändern (Oberfläche; beide Spieler dürfen alle Paare ändern, wie Hub). act:
//   "confirm" a b – „zu prüfen“ bestätigen (a und b müssen gerade ein Paar sein)
//   "link" a b    – a und b verknüpfen (Partner wählen); bisherige Partner werden „ohne Partner“. Ist einer der beiden
//                   Shiny, wird das Paar fest (locks) – danach geht keine Aktion mehr an die beiden (Nico, 07.12.2026)
//   "unlink" a b  – Paar trennen, beide ohne Partner
//   "none" a      – a ohne Partner (trennt ein bestehendes Paar)
//   "ignore" a    – a gehört nicht zum Run
//   "restore" a   – a zurück auf automatisch
// nullopt = nicht erlaubt: unbekannter Schlüssel (auch Verschwundene), festes Paar, b nicht auf der anderen Seite.
struct LinkEdit
{
    soul::Pins pins;
    std::set<std::string> locks;
};
std::optional<LinkEdit> linkAction(const Shared& s, const std::string& act, const std::string& a, const std::string& b = {});

nlohmann::json sharedToJson(const Shared& s);
// nullopt: kein Stand dieser App – Website-Session (team1, box1 …) oder kein Objekt. {} = leerer Stand.
std::optional<Shared> sharedFromJson(const nlohmann::json& j);

// Zusammenführen bei Konflikt (wie Hub mergeSharedState): base = letzter gemeinsamer Stand (nullptr = unbekannt →
// bei Pins gilt die Datenbank), local = eigener, server = aus der Datenbank. Eigene Seite (mySlot 1/2) immer von hier,
// die andere von der Datenbank; Pins je Schlüssel: hier geändert → eigener, sonst Datenbank; Locks: Vereinigung.
Shared merge(const Shared* base, const Shared& local, const Shared& server, int mySlot);

// Pins ↔ JSON (null = ohne Partner, "x" = ignoriert)
nlohmann::json pinsToJson(const soul::Pins& p);
soul::Pins pinsFromJson(const nlohmann::json& j);

bool validKey(const std::string& key);   // „<hex>-<tid>-<sid>[#n]“

} // namespace duo
} // namespace nuzlocke
