// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Pokédex-Logik: Suche, Entwicklungswege, Fundorte zusammenfassen, deutsche Texte für Entwicklungen und Methoden.
// Kein Qt → auch auf Android nutzbar. Texte sind deutsch (die App ist deutsch).

#pragma once

#include <string>
#include <vector>

namespace nuzlocke {

class GameData;
struct Evolution;
struct BattleData;
struct SpeciesInfo;

// Teilwort im deutschen oder englischen Namen (Groß/Klein egal, auch bei Umlauten) oder Nummer („39“, „#039“).
// Leere Suche = alle Pokémon. Ergebnis aufsteigend nach Nummer.
std::vector<int> searchSpecies(const GameData& data, const std::string& query);

// Kleinbuchstaben für Vergleiche: ASCII plus Ä Ö Ü É (UTF-8) – so wie die Suche oben
std::string foldText(const std::string& s);

// Vorentwicklung (0 = keine)
int preEvolution(const GameData& data, int species);

// Ein Schritt auf einem Entwicklungsweg: species entsteht aus from über from.evolutions[evolution] (-1 = Grundstufe)
struct EvolutionStep
{
    int species = 0;
    int from = 0;
    int evolution = -1;
};
// Alle Wege von der Grundstufe der Familie bis zu jeder Endstufe (Evoli: 7 Wege). Mindestens ein Weg mit einem Schritt.
// Mehrere Entwicklungen zum selben Ziel (Barschwa: Schönheit oder Tausch) sind ein Weg – evolution = die erste davon.
std::vector<std::vector<EvolutionStep>> evolutionPaths(const GameData& data, int species);

// „Lv. 16“, „Donnerstein“, „Zuneigung, tagsüber“, „Lv.-Up am Kraterberg“ …
std::string describeEvolution(const GameData& data, const Evolution& evo);
// Alle Entwicklungen von from zu to in einem Text: dieselbe Bedingung tagsüber und nachts = ohne Tageszeit (so legt der
// Randomizer „Entwicklungen erleichtern“ die Tausch-Entwicklungen an: „Lv.-Up, trägt Metallmantel“), sonst mit „oder“
std::string describeEvolutionsTo(const GameData& data, const SpeciesInfo& from, int to);

// „87,5 % ♂ · 12,5 % ♀“, „nur ♂“, „geschlechtslos“
std::string genderText(int gender);

// Fundorte eines Pokémon, je Ort zusammengefasst (Gras morgens/tags/nachts in einer Zeile)
struct EncounterRow
{
    std::string label;       // „Gras“, „Surfen“, „Profiangel“, „Schwarm“ …
    std::string detail;      // „morgens 50 % · tags 50 % · nachts 40 %“ / „30 %“ / „mit Pokéradar“
    std::string levels;      // „Lv. 2–3“ (leer, wenn unbekannt)
};
struct EncounterPlace
{
    std::string location;    // „Route 201“
    std::string area;        // Teilbereich (oft leer)
    std::vector<EncounterRow> rows;
};
std::vector<EncounterPlace> encounterPlaces(const GameData& data, int species);

// Ei-Attacken: Ei-Attacken stehen im Spiel nur bei der Grundstufe → für Weiterentwicklungen von dort nehmen
const std::vector<int>& eggMoves(const GameData& data, int species);

} // namespace nuzlocke
