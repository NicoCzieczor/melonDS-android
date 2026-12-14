// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Schadensrechner Gen 4 (Platin) und Gen 5 (S2/W2), Generation aus den Spieldaten (GameData::generation).
// 1:1 übertragen aus dem Hub: DamageCalc/app.js calculate() (Fähigkeiten, Items, Bedingungen) und
// DamageCalc/mechanics.js (Statuswerte, Stufen, rollsGen4/rollsGen5, Ketten in 4096steln, KO-Chance, Initiative) –
// gleiche Rundung, gleiche Reihenfolge. Geprüft gegen den echten Hub-Code (tools/pokehub/check-damage.mjs).
// Gen 5 zusätzlich nach dem Decomp (fuddlesworth/pokebw2, server_flow.c ServerEvent_CalculationDamage und die
// Handler): Juwelen (×1,5, nur erster Treffer), Evolith nur bei Pokémon, die sich noch entwickeln, Muskelband/
// Schlauglas 4505/4096 (ItemAttackValueToRatio; Hub: 4506), Psychoschock/Psychostoß/Mystoschwert treffen die
// Verteidigung, Schmarotzer greift mit dem Angriff des Ziels an.

#pragma once

#include <array>
#include <string>
#include <vector>

namespace nuzlocke {

class GameData;

enum class Weather { None, Sun, Rain };

// Werte-Reihenfolge wie in GameData: 0 KP, 1 Ang, 2 Vert, 3 SpAng, 4 SpVert, 5 Init
struct DamageSide
{
    int species = 0;
    int form = -1;
    int level = 50;
    int nature = 0;                          // 0 … 24 in Spiel-Reihenfolge (0 = Robust, neutral)
    std::array<int, 6> iv{31, 31, 31, 31, 31, 31};
    std::array<int, 6> ev{0, 0, 0, 0, 0, 0};
    int stageAtk = 0, stageSpA = 0, stageDef = 0, stageSpD = 0, stageSpe = 0;   // −6 … +6
    std::string ability;                     // Schlüssel wie im Hub ("huge-power"), leer = keine
    std::string item;                        // Schlüssel wie im Hub ("life-orb"), leer = keins
    bool paralyzed = false;
};

struct DamageInput
{
    DamageSide atk, def;
    int move = 0;
    int powerOverride = 0;                   // für Attacken mit variabler Stärke (Rückkehr …)
    bool burn = false;                       // Angreifer verbrannt
    bool screens = false;                    // Reflektor bzw. Lichtschild beim Verteidiger
    Weather weather = Weather::None;
    bool pinch = false;                      // Notdurft (Großbrand, Sturzbach, Notdünger, Hexaplaga)
    int defHpPercent = 100;                  // aktuelle KP des Verteidigers in Prozent
};

struct KoInfo
{
    int hits = 0;                            // 0 = kein KO in 8 Treffern
    double chance = 0;
    int sureHits = 0;                        // ab so vielen Treffern sicher (0 = unbekannt)
};

struct DamageResult
{
    bool ok = false;
    std::string message;                     // statt Ergebnis (Status-Attacke, Stärke fehlt …)
    std::vector<int> rolls, crits;           // 16 Schadenswerte erster Treffer (normal / Volltreffer), aufsteigend
    std::vector<int> later, laterCrits;      // folgende Treffer (Resistenz-Beere wirkt nur beim ersten)
    int hp = 0, hpCur = 0;                   // KP des Verteidigers (voll / aktuell)
    double eff = 1;                          // Typ-Wirkung
    bool stab = false;
    bool physical = true;
    int power = 0, atk = 0, def = 0;         // fertige Werte (nach Stufen, Fähigkeiten, Items)
    int fixed = -1;                          // fester Schaden (Drachenwut …), sonst -1
    std::string immuneBy;                    // Fähigkeits-Schlüssel, die den Treffer verhindert (Schwebe …)
    std::vector<std::string> firstOnly;      // was nur beim ersten Treffer wirkt (Resistenz-Beere)
    KoInfo ko, koCrit;
    int speedAtk = 0, speedDef = 0, priority = 0;
};

DamageResult calculateDamage(const GameData& data, const DamageInput& in);

// Welche Werte eine Attacke in dieser Generation benutzt (für die Eingabefelder der Seite)
struct DamageStats
{
    bool foeAttack = false;                  // Schmarotzer (Gen 5): Angriff und Angriffs-Stufe des Ziels
    bool physicalDefense = false;            // trifft die Verteidigung (physisch, Psychoschock & Co.)
};
DamageStats damageStats(const GameData& data, int move);

// Items, die der Rechner kennt – Schlüssel wie im Hub; onlySpecies leer = alle Pokémon; gen = ab dieser Generation
struct DamageItem
{
    const char* key;
    const char* nameDe;
    bool attacker;                           // wirkt beim Angreifer (sonst beim Verteidiger; Wahlschal: beide)
    bool defender;
    std::vector<int> onlySpecies;
    int gen = 4;
};
const std::vector<DamageItem>& damageItems();
// Kann das Item bei diesem Pokémon in dieser Generation gewählt werden? (Evolith: nur, wenn es sich entwickelt)
bool damageItemUsable(const GameData& data, const DamageItem& item, int species);

// Hat die Fähigkeit im Rechner eine Wirkung (in der Generation)? notdurft: Typ, den sie bei wenig KP verstärkt
bool abilityHasEffect(const std::string& key, int gen = 4);
std::string abilityPinchType(const std::string& key, int gen = 4);

// Bausteine (wie mechanics.js), auch für Tests
int calcStat(int base, int iv, int ev, int level, int natureSign);
int calcHp(int base, int iv, int ev, int level);
int applyStage(int stat, int stage);
int chainMods(const std::vector<double>& mods);   // Gen 5: Faktoren als Kette in 4096steln
KoInfo koChance(const std::vector<int>& rolls, int hp, const std::vector<int>& first, int maxHits = 8);

} // namespace nuzlocke
