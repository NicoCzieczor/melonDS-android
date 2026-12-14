// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Fangchance, exakt wie im Spiel:
//   Gen 4 (Platin) – pret/pokeplatinum CalcCatchShakes, wie im Hub (Catchrate/main.js probGen34): echte KP statt
//                    Prozent, Ball-Faktor in Zehnteln, vier Schüttel-Prüfungen.
//   Gen 5 (S2/W2)  – fuddlesworth/pokebw2 CheckBallCapture (src/battle/server/server_flow_sub.c): Festkomma in
//                    4096steln wie die DS-Hardware (FX_Mul/FX_Div/FX_Sqrt), dunkles Gras, drei Schüttel-Prüfungen,
//                    Kritischer Fang (eine Prüfung) – beides hängt an der Zahl gefangener Arten im Pokédex.
//                    Der Hub rechnet Gen 5 nur vereinfacht (P = a ÷ 255), deshalb geprüft gegen eine eigene
//                    Übertragung des Decomp-Codes (tools/pokehub/check-catch.mjs --gen5).
// Max-KP werden aus Basis-KP und Level geschätzt (durchschnittliche DVs, keine EVs) – genau wie im Hub.

#pragma once

#include <string>
#include <vector>

namespace nuzlocke {

class GameData;

enum class CatchStatus { None, SleepFreeze, Other };   // Schlaf/Eis ×2 (Gen 5: ×2,5), Paralyse/Gift/Brand ×1,5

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
    bool diving = false;        // Tauchball: Surfen, Angeln (Gen 4 auch unter Wasser)
    bool caughtBefore = false;  // Wiederball
    int turn = 1;               // aktuelle Runde (1 = erste), Timerball
    bool darkGrass = false;     // Gen 5: Kampf im dunklen Gras
    int dexCaught = 0;          // Gen 5: gefangene Arten im Pokédex (Kritischer Fang, dunkles Gras)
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

// Bälle des Spiels in Spiel-Reihenfolge, je mit Chance für diese Situation
std::vector<BallChance> catchChances(const GameData& data, const CatchInput& in);

// Schalter der Seite für besondere Lagen (Bälle, Gras) – Texte passend zur Generation
struct CatchCondition
{
    std::string key;            // Feld in CatchInput bzw. in der Ansicht: firstTurn, dark, diving, caught, darkGrass
    std::string label;          // „Erste Runde“
    std::string hint;           // „Flottball ×5“
};
std::vector<CatchCondition> catchConditions(const GameData& data);
// Stufen „gefangene Arten“ (Gen 5, sonst leer): Untergrenze + Text („31–150“)
struct DexStep { int value; std::string text; };
std::vector<DexStep> catchDexSteps(const GameData& data);

// Bausteine (auch für die Prüfungen)
int estimateMaxHp(int baseHp, int level);
double catchProbabilityGen4(int catchRate, int ballTenths, int maxHp, int curHp, CatchStatus status);
// Gen 5: Ball-Faktor als Festkomma (4096 = ×1); Ergebnis enthält den Kritischen Fang
double catchProbabilityGen5(int catchRate, int ballFx, int maxHp, int curHp, CatchStatus status, bool darkGrass,
                            int dexCaught, double* criticalChance = nullptr);
int throwsNeeded(double p, double target);

} // namespace nuzlocke
