// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Fangchance in Gen 4 (Platin), exakt wie im Spiel (pret/pokeplatinum CalcCatchShakes) und wie im Hub
// (Catchrate/main.js probGen34): echte KP statt Prozent, Ball-Faktor in Zehnteln, vier Schüttel-Prüfungen.
// Max-KP werden aus Basis-KP und Level geschätzt (durchschnittliche DVs, keine EVs) – genau wie im Hub.

#pragma once

#include <string>
#include <vector>

namespace nuzlocke {

class GameData;

enum class CatchStatus { None, SleepFreeze, Other };   // Schlaf/Eis ×2, Paralyse/Gift/Brand ×1,5

struct CatchInput
{
    int species = 0;
    int form = -1;              // -1 Grundform
    int level = 20;             // Level des wilden Pokémon (KP-Schätzung, Nestball)
    double hpPercent = 100;     // verbleibende KP in Prozent
    bool falseSwipe = false;    // Trugschlag: genau 1 KP
    CatchStatus status = CatchStatus::None;
    bool firstTurn = false;     // Flottball
    bool darkOrCave = false;    // Finsterball: nachts oder in Höhlen
    bool diving = false;        // Tauchball: Surfen, Angeln, unter Wasser
    bool caughtBefore = false;  // Wiederball
    int turn = 1;               // aktuelle Runde (1 = erste), Timerball
};

struct BallChance
{
    int item = 0;               // Item-Nummer im Spiel (4 = Pokéball …)
    std::string key;            // "poke-ball" (auch Name des Item-Sprites bei PokeAPI)
    std::string name;           // „Pokéball“
    double multiplier = 1;      // wirksamer Faktor (z. B. Netzball 3 bei Wasser/Käfer)
    double probability = 0;     // 0 … 1
    int throwsFor90 = -1;       // Würfe für 90 % Gesamtchance (-1 = unmöglich)
    std::string note;           // Bedingung, z. B. „Wasser/Käfer“, „nur Großmoor“
};

// Platin-Bälle in Spiel-Reihenfolge, je mit Chance für diese Situation
std::vector<BallChance> catchChances(const GameData& data, const CatchInput& in);

// Bausteine (auch für die Prüfung gegen den Hub)
int estimateMaxHp(int baseHp, int level);
double catchProbabilityGen4(int catchRate, int ballTenths, int maxHp, int curHp, CatchStatus status);
int throwsNeeded(double p, double target);

} // namespace nuzlocke
