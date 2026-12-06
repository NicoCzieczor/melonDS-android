// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Typ-Effektivität (Gen 4, aus der Typentabelle in GameData). Grundlage der Typen-Seite und später des Schadensrechners.
// Logik wie im Hub (DamageCalc/mechanics.js: typeEffs + product). Typ-Nummern siehe game_data.h; -1 = kein Typ.

#pragma once

#include <vector>

namespace nuzlocke {

class GameData;

// Wirkung eines Angriffstyps auf einen Verteidiger mit einem oder zwei Typen: 0, 0.25, 0.5, 1, 2 oder 4.
// def2 = -1 oder gleich def1 → nur ein Typ.
double typeEffectiveness(const GameData& data, int atk, int def1, int def2 = -1);

// Typen nach Wirkung sortiert (jeweils aufsteigende Typ-Nummer). Typ „???“ zählt nicht mit.
struct TypeGroups
{
    std::vector<int> x4, x2, x1, x05, x025, x0;
};

// Verteidiger def1(/def2): Wie wirken Attacken jedes Typs?
TypeGroups defenseProfile(const GameData& data, int def1, int def2 = -1);

// Angriffstyp atk: Wie wirkt er gegen jeden einzelnen Typ?
TypeGroups offenseProfile(const GameData& data, int atk);

// Alle Pokémon (Grundform) mit genau dieser Typ-Kombination. def2 = -1 → nur Pokémon mit einem einzigen Typ.
std::vector<int> speciesWithTypes(const GameData& data, int t1, int t2 = -1);

// Anzahl der echten Typen (ohne „???“ am Ende)
int realTypeCount(const GameData& data);

} // namespace nuzlocke
