// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Begegnungen (Phase 8, Regeln von Nico und Freund: CLAUDE.md 10.1): aus einem Kampf (battle.h) wird ein Eintrag im
// Run (RunEncounter) – nur Wildkämpfe, Trainer/Link/Kampfzone/Pal-Park/Fang-Tutorial zählen nicht.
// Kein Qt, kein melonDS, keine Threads.

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "nuzlocke/core/battle.h"
#include "nuzlocke/core/run_state.h"

namespace nuzlocke {

class GameData;

// Art der Begegnung (RunEncounter::kind) aus Kampfart und Kampf-Status; "" = keine Wildbegegnung (Trainer usw.)
std::string encounterKind(const LiveBattle& b);

// Beendeter Kampf → Eintrag für den Run; nullopt = keine Wildbegegnung oder kein Gegner lesbar
std::optional<RunEncounter> encounterFromBattle(const GameData& d, const LiveBattle& b, int64_t nowMs);

// Lesbare Zeile fürs Log: „Wildkampf: Staralili (Lv 3) auf Route 201“ (+ „ – geflohen“, wenn beendet)
std::string describeBattle(const GameData& d, const LiveBattle& b);

// ── Regeln (CLAUDE.md 10.1, Stand „GILT“ vom 07.12.2026) ───────────────────────────────────────────────────────
//
// Entwicklungsreihe („Familie“) aus den Entwicklungsdaten: alle Arten, die über Entwicklungen verbunden sind. Nico und
// Freund: Familien aus den Originaldaten – Randomizer ändern nur die Methoden, nicht die Ziele (geprüft 07.12.).
struct Family
{
    std::vector<int> members;    // aufsteigend
    std::vector<int> ends;       // Endstufen (entwickeln sich nicht weiter)
    bool branched = false;       // mehr als eine Endstufe (Trasla, Schneppke, Rabauz …)
    bool eevee = false;          // Evoli-Reihe: jede Entwicklung für sich (Glücksrad)
    bool isEnd(int species) const;
};
class Families
{
public:
    explicit Families(const GameData& d);
    // Familie einer Art; nullptr = unbekannt
    const Family* of(int species) const;
    const std::vector<Family>& all() const { return list; }

private:
    std::vector<Family> list;
    std::vector<int> index;      // Art → Index in list, -1
};

// Auswertung eines Runs: je Ort die Erstbegegnung und welche Arten gerade gesperrt sind.
// Ablauf in Spielzeit-Reihenfolge (Grundstand, Begegnungen, Fänge, Tode):
//  - Es zählt nur die erste Begegnung je Ort. Nicht mit: Doppelkämpfe, Statics/Honigbaum/Wanderer (beim Erhalten
//    frei), gesperrte Familie (Reroll: die nächste zählt). Ein Shiny als erste Begegnung zählt (auch aus gesperrter
//    Familie, Nico 10.12.: „Pech und Glück zugleich“); später gefangene Shinys sind beim Erhalten frei.
//  - Gefangen (Ergebnis „gefangen“ oder das Pokémon taucht im Run auf) sperrt die Familie (Dupe), verpasst sperrt sie
//    für immer, Tod sperrt sie für immer – auch bei Geschenken/Statics.
//  - Verzweigte Familien: lebt ein eigenes Mitglied → alles Dupe. Stamm/Zwischenstufe tot oder bei der Erstbegegnung
//    verpasst → Stamm + Zwischenstufen weg, von den Endstufen bleiben (Anzahl − 1) frei, wer zuerst kommt. Endstufe tot
//    oder verpasst → ganze Familie weg.
//  - Evoli: jede Entwicklung für sich (gefangen/entwickelt, tot, verpasst). Evoli tot oder verpasst → Glücksrad unter
//    den noch offenen Entwicklungen (fest aus dem Schlüssel berechnet, beide Apps sehen dasselbe). Evoli selbst ist
//    frei, solange eine Entwicklung offen ist.
// Die App zeigt nur an, sie erzwingt nichts (Gentlemen's Agreement).
struct RouteResult
{
    int route = -1;              // Index in GameData::routes
    enum State { Open, Caught, Missed } state = Open;
    int encounter = -1;          // zählende Begegnung (Index in RunState::encounters), -1 = noch keine
    std::string monId;           // Caught: Schlüssel des gefangenen Pokémon
    struct Skip { int encounter = -1; std::string why; };
    std::vector<Skip> skipped;   // Begegnungen davor, die nicht zählten (mit Grund)
    int later = 0;               // Begegnungen danach (egal)
};
// Eine Sperre zum Anzeigen (Nico 10.12.: nicht jede Art einzeln, sondern je Sperre ein Pokémon): Vertreter = die
// Art, um die es geht – bei Dupes die Art, die das eigene Pokémon gerade hat, bei verpasst die verpasste, bei Tod die
// Art beim Tod, beim Glücksrad die gesperrte Entwicklung. covers = alle Arten, die diese Sperre sperrt.
struct BlockGroup
{
    int rep = 0;
    std::string why;
    std::vector<int> covers;     // aufsteigend
};

struct EncounterEval
{
    std::vector<RouteResult> routes;          // je GameData::routes
    std::map<int, std::string> blocked;       // Art → Grund („Dupe: Bidiza“, „Verpasst auf Route 203“, „Tod: Kirlia“, „Glücksrad“)
    std::map<int, std::string> blockedBy;     // Art → Schlüssel des Pokémon, das die Sperre auslöst (eigenes Pokémon oder
                                              // Gegner einer Begegnung in RunState::encounters); fehlt = keins
    std::map<int, std::string> wheel;         // Evoli-Glücksrad: gesperrte Entwicklung → wodurch („Evoli tot“)
    std::vector<BlockGroup> groups;           // dieselben Sperren zusammengefasst (sortiert: verpasst, tot, Glücksrad,
                                              // Dupe, dann Vertreter)
};
EncounterEval evaluateEncounters(const GameData& d, const RunState& run);

// „Falsch entwickelt“ (CLAUDE.md 10.1, Nico 13.12.2026: direkt tot, von Hand zurücknehmbar wie ein K.O.): Hat sich das
// Pokémon `id` von `from` in eine gesperrte Art `to` entwickelt (Rabauz → schon benutztes Kapoera, Evoli → Flamara,
// das man schon hat)? Gerechnet wird ohne dieses Pokémon. Ist die alte Art aus demselben Grund gesperrt, zählt es nicht
// (ein beim Erhalten freies Ei/Geschenk aus einer toten Familie darf sich weiter entwickeln).
struct WrongEvolution
{
    std::string why;             // Grund der Sperre („Dupe: Kapoera“, „Glücksrad (Tod: Evoli)“ …), "" = in Ordnung
    // Erklärung zum Nachlesen (Nico 13.12.: „20 Stunden später weiß ich doch nicht mehr, was los war“), beim Tod
    // festgehalten: „Rabauz hat sich zu Kapoera entwickelt – Kapoera war schon gesperrt. Endstufe schon genommen:
    // Kapoera „KICKY“ (gefangen auf Route 207).“
    std::string text;
};
WrongEvolution wrongEvolution(const GameData& d, const RunState& run, const std::string& id, int from, int to);

// Art einer Sperre aus ihrem Grund (die Gründe macht evaluateEncounters, auch beim Partner): "missed" (verpasst),
// "dead" (Tod), "wheel" (Evoli-Glücksrad), "dupe" (gefangen/genommen). Ein Partner-Grund „bei Kai: …“ zählt nach
// dem Teil hinter dem Doppelpunkt.
std::string blockKind(const std::string& why);

// Zählt ein (laufender) Wildkampf als Erstbegegnung?
struct BattleVerdict
{
    enum Kind { None, Counts, RouteDone, Blocked, Double, Exempt, Shiny, NoRoute } kind = None;
    int route = -1;
    std::string text;            // „Erstbegegnung Route 203 – zählt“, „Route 203 schon erledigt“ …
};
BattleVerdict judgeBattle(const GameData& d, const EncounterEval& ev, const LiveBattle& b);

} // namespace nuzlocke
