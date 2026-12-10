// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Was ist zwischen zwei Ständen desselben Spielstands passiert? Aus einem Stand (SaveContents) wird ein kleiner Abzug
// gemacht und mit dem vorigen verglichen – heraus kommen Ereignisse: gefangen, besiegt, Level, Entwicklung,
// Team ↔ Box, Orden …
// Port von Hub LiveTest/live-diff.js (Commit 41aeb58, für Platin), Tests wie dort (tests/live-diff.test.cjs) in
// nuzlocke_check tracker-test.
//
// Ein Pokémon erkennt man am Schlüssel PID-TID-SID (Pokemon::key()) – der bleibt beim Verschieben, Aufleveln und
// Entwickeln gleich. Was daraus dauerhaft folgt (tot bleibt tot …), entscheidet run_state, nicht dieser Vergleich.
//
// Kein Qt, kein melonDS, keine Threads.

#pragma once

#include <array>
#include <string>
#include <unordered_map>
#include <vector>

#include "nuzlocke/core/pk4.h"

namespace nuzlocke {

struct SaveContents;

enum class MonArea { Party, Box, Daycare };

// Ein Pokémon im Abzug
struct MonSnap
{
    std::string id;                 // Pokemon::key(); Doppelgänger (geklont, Ninjatom): „…#2“, „…#3“
    int species = 0, form = 0;
    std::string nick;               // nur, wenn es einen Spitznamen hat (wie Hub)
    int level = 0;                  // Pension: Level mit den dort gesammelten EP
    int hp = 0, maxHp = 0;
    bool egg = false, shiny = false;
    bool own = false;               // TID/SID = Trainer des Spielstands
    std::string ot;
    int met = 0, metLevel = 0;      // Fangort (Platin-/DP-Feld wie pt-save.js), Fanglevel
    int eggMet = 0;                 // Ei-Ort (0 = kein Ei gewesen)
    int ball = 0;
    Pk4Date metDate;
    MonArea area = MonArea::Party;
    int box = -1, slot = 0;
};

struct RunSnapshot
{
    std::string game = "platinum";
    std::string name;
    int tid = 0, sid = 0;
    long long time = 0;             // Spielzeit in Sekunden
    std::array<bool, 8> badges{};
    int map = -1;                   // Karte, auf der der Spieler steht (GameData::maps), -1 = unbekannt
    std::vector<MonSnap> mons;      // Reihenfolge: Team, Boxen, Pension (wie Hub)
    std::unordered_map<std::string, size_t> index;   // id → Platz in mons

    const MonSnap* find(const std::string& id) const;
};

// Abzug aus einem gelesenen Stand (Team, Boxen, Pension, Trainer)
RunSnapshot makeSnapshot(const SaveContents& s);

// Derselbe Spielstand (Spiel und Trainer)?
bool sameRun(const RunSnapshot& a, const RunSnapshot& b);

struct SnapshotCounts { int party = 0, box = 0, daycare = 0, fainted = 0, badges = 0; };
SnapshotCounts counts(const RunSnapshot& s);

enum class EventType
{
    Switch,     // anderer Trainer oder anderes Spiel – nicht vergleichbar
    Rewind,     // Spielzeit läuft rückwärts (Savestate/älterer Stand geladen) – nicht vergleichen
    Badge,      // neuer Orden (bit 0–7)
    Catch,      // neues eigenes Pokémon
    Gift,       // neues Pokémon mit fremdem Originaltrainer (Geschenk, Tausch)
    Egg,        // neues Ei
    Faint,      // Team-Pokémon: KP auf 0 (kein Ei)
    Heal,       // war besiegt, hat wieder KP (oder nicht mehr im Team)
    Hatch,      // Ei geschlüpft
    Evolve,     // andere Art, gleicher Schlüssel (from = alte Art)
    Level,      // Level gestiegen (from = altes Level)
    Move,       // Team ↔ Box ↔ Pension (fromArea, fromBox)
    Gone,       // nicht mehr da (freigelassen – oder nur kurz am Cursor im PC, das klärt run_state)
};
const char* eventName(EventType t);   // "catch", "faint" … wie im Hub

struct RunEvent
{
    EventType type = EventType::Switch;
    MonSnap mon;                    // bei Gone: der Stand vorher
    int from = 0;                   // Evolve: alte Art; Level: altes Level
    MonArea fromArea = MonArea::Party;
    int fromBox = -1;
    int bit = -1;                   // Badge
    long long fromTime = 0, toTime = 0;   // Rewind
};

// Ereignisse von a (vorher) nach b (jetzt). Reihenfolge wie im Hub: Orden, dann je Pokémon in Abzug-Reihenfolge
// (neu/Schlüpfen/Entwicklung/K.O./Heilung), dann Verschwundene, zuletzt Level und Umzüge.
std::vector<RunEvent> diffSnapshots(const RunSnapshot& a, const RunSnapshot& b);

} // namespace nuzlocke
