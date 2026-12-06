// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Schadensrechner Gen 4 (Platin). 1:1 übertragen aus dem Hub: DamageCalc/app.js calculate() (Fähigkeiten, Items,
// Bedingungen) und DamageCalc/mechanics.js (Statuswerte, Stufen, rollsGen4, KO-Chance, Initiative) – gleiche Rundung,
// gleiche Reihenfolge. Geprüft gegen den echten Hub-Code (tools/pokehub/check-damage.mjs).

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

// Items, die der Rechner kennt (Gen 4) – Schlüssel wie im Hub; onlySpecies leer = alle Pokémon
struct DamageItem
{
    const char* key;
    const char* nameDe;
    bool attacker;                           // wirkt beim Angreifer (sonst beim Verteidiger; Wahlschal: beide)
    bool defender;
    std::vector<int> onlySpecies;
};
const std::vector<DamageItem>& damageItems();

// Hat die Fähigkeit im Rechner eine Wirkung (Gen 4)? notdurft: Typ, den sie bei wenig KP verstärkt ("" = keiner)
bool abilityHasEffect(const std::string& key);
std::string abilityPinchType(const std::string& key);

// Bausteine (wie mechanics.js), auch für Tests
int calcStat(int base, int iv, int ev, int level, int natureSign);
int calcHp(int base, int iv, int ev, int level);
int applyStage(int stat, int stage);
KoInfo koChance(const std::vector<int>& rolls, int hp, const std::vector<int>& first, int maxHits = 8);

} // namespace nuzlocke
