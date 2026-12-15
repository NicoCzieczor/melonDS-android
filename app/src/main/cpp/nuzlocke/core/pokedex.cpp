// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/pokedex.h"
#include "nuzlocke/core/game_data.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <tuple>

namespace nuzlocke {

namespace {

// Kleinbuchstaben für den Vergleich – ASCII plus die Großbuchstaben, die in deutschen Namen vorkommen (UTF-8)
std::string fold(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++)
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c >= 'A' && c <= 'Z')
            out += char(c - 'A' + 'a');
        else if (c == 0xC3 && i + 1 < s.size())
        {
            unsigned char n = static_cast<unsigned char>(s[i + 1]);
            if (n == 0x84 || n == 0x96 || n == 0x9C || n == 0x89)   // Ä Ö Ü É → ä ö ü é
                n += 0x20;
            out += char(c);
            out += char(n);
            i++;
        }
        else
            out += char(c);
    }
    return out;
}

std::string itemName(const GameData& d, int id)
{
    return id > 0 && id < int(d.items.size()) ? d.items[id].de : "Item " + std::to_string(id);
}

std::string level(int lv) { return "Lv. " + std::to_string(lv); }

} // namespace

std::string foldText(const std::string& s)
{
    return fold(s);
}

std::vector<int> searchSpecies(const GameData& data, const std::string& query)
{
    std::string q = query;
    q.erase(0, q.find_first_not_of(" #"));
    while (!q.empty() && q.back() == ' ')
        q.pop_back();

    std::vector<int> out;
    const bool digits = !q.empty() && std::all_of(q.begin(), q.end(), [](char c) { return c >= '0' && c <= '9'; });
    if (digits)
    {
        // Führende Nullen egal („039“ = 39); Nummern, die so anfangen („39“ → 39, 390 … 399)
        q.erase(0, std::min(q.find_first_not_of('0'), q.size() - 1));
        for (int id = 1; id <= data.speciesCount(); id++)
            if (std::to_string(id).rfind(q, 0) == 0)
                out.push_back(id);
        std::stable_sort(out.begin(), out.end(), [&](int a, int b) {
            return (std::to_string(a) == q) > (std::to_string(b) == q);   // genaue Nummer zuerst
        });
        return out;
    }

    const std::string f = fold(q);
    for (int id = 1; id <= data.speciesCount(); id++)
    {
        const SpeciesInfo& s = data.species[id];
        if (f.empty() || fold(s.de).find(f) != std::string::npos || fold(s.en).find(f) != std::string::npos)
            out.push_back(id);
    }
    return out;
}

int preEvolution(const GameData& data, int species)
{
    for (int id = 1; id <= data.speciesCount(); id++)
        for (const Evolution& e : data.species[id].evolutions)
            if (e.to == species)
                return id;
    return 0;
}

std::vector<std::vector<EvolutionStep>> evolutionPaths(const GameData& data, int species)
{
    int root = species;
    for (int guard = 0; guard < 5; guard++)
    {
        const int pre = preEvolution(data, root);
        if (!pre)
            break;
        root = pre;
    }

    std::vector<std::vector<EvolutionStep>> paths;
    std::vector<EvolutionStep> current{{root, 0, -1}};
    std::function<void(int)> walk = [&](int id) {
        const auto& evos = data.species[id].evolutions;
        if (evos.empty() || current.size() > 4)
        {
            paths.push_back(current);
            return;
        }
        for (int i = 0; i < int(evos.size()); i++)
        {
            if (evos[i].to <= 0 || evos[i].to > data.speciesCount())
                continue;
            // Weiteres Ziel, das schon ein früherer Eintrag hat (Tag + Nacht, Schönheit oder Tausch) → kein eigener Weg
            if (std::any_of(evos.begin(), evos.begin() + i, [&](const Evolution& e) { return e.to == evos[i].to; }))
                continue;
            current.push_back({evos[i].to, id, i});
            walk(evos[i].to);
            current.pop_back();
        }
    };
    walk(root);
    if (paths.empty())
        paths.push_back(current);
    return paths;
}

std::string describeEvolution(const GameData& d, const Evolution& e)
{
    const std::string& m = e.method;
    const std::string item = itemName(d, e.item);
    // Orte (Magnetfeld, Moos-/Eisfelsen) sind je Spiel anders – stehen in den Daten
    if (auto it = d.evoPlaces.find(m); it != d.evoPlaces.end())
        return it->second;
    if (m == "level") return level(e.level);
    if (m == "level_happiness") return "Zuneigung";
    if (m == "level_happiness_day") return "Zuneigung, tagsüber";
    if (m == "level_happiness_night") return "Zuneigung, nachts";
    if (m == "trade") return "Tausch";
    if (m == "trade_with_species")
        return "Tausch gegen " + (e.species > 0 && e.species < int(d.species.size()) ? d.species[e.species].de : std::string("?"));
    if (m == "trade_with_held_item") return "Tausch, trägt " + item;
    if (m == "use_item") return item;
    if (m == "level_atk_gt_def") return level(e.level) + ", Angriff > Vert.";
    if (m == "level_atk_eq_def") return level(e.level) + ", Angriff = Vert.";
    if (m == "level_atk_lt_def") return level(e.level) + ", Angriff < Vert.";
    if (m == "level_pid_low" || m == "level_pid_high") return level(e.level) + " (Zufall)";
    if (m == "level_ninjask") return level(e.level);
    if (m == "level_shedinja") return level(e.level) + ", freier Platz + Pokéball";
    if (m == "level_beauty") return "Lv.-Up mit hoher Schönheit";
    if (m == "use_item_male") return item + " (♂)";
    if (m == "use_item_female") return item + " (♀)";
    if (m == "level_with_held_item") return "Lv.-Up, trägt " + item;   // Tag + Nacht (describeEvolutionsTo)
    if (m == "level_with_held_item_day") return "Lv.-Up tagsüber, trägt " + item;
    if (m == "level_with_held_item_night") return "Lv.-Up nachts, trägt " + item;
    if (m == "level_know_move")
        return "Lv.-Up mit " + (e.move > 0 && e.move < int(d.moves.size()) ? d.moves[e.move].de : "Attacke");
    if (m == "level_species_in_party")
        return "Lv.-Up mit " + (e.species > 0 && e.species < int(d.species.size()) ? d.species[e.species].de : "?") + " im Team";
    if (m == "level_male") return level(e.level) + " (♂)";
    if (m == "level_female") return level(e.level) + " (♀)";
    if (m == "level_magnetic_field") return "Lv.-Up am Kraterberg";
    if (m == "level_moss_rock") return "Lv.-Up am Moosfelsen (Ewigwald)";
    if (m == "level_ice_rock") return "Lv.-Up am Eisfelsen (Route 217)";
    return m;
}

std::string describeEvolutionsTo(const GameData& d, const SpeciesInfo& from, int to)
{
    std::vector<Evolution> list;
    for (const Evolution& e : from.evolutions)
        if (e.to == to)
            list.push_back(e);
    // Tag- und Nacht-Fassung derselben Bedingung → eine ohne Tageszeit („level_happiness_day“ + „…_night“ = „level_happiness“)
    auto base = [](const std::string& m) {
        for (const char* suffix : {"_day", "_night"})
        {
            const size_t n = std::char_traits<char>::length(suffix);
            if (m.size() > n && m.compare(m.size() - n, n, suffix) == 0)
                return m.substr(0, m.size() - n);
        }
        return std::string();
    };
    std::vector<bool> used(list.size(), false);
    std::vector<std::string> texts;
    for (size_t i = 0; i < list.size(); i++)
    {
        if (used[i])
            continue;
        Evolution e = list[i];
        const std::string b = base(e.method);
        if (!b.empty())
            for (size_t j = i + 1; j < list.size(); j++)
            {
                const Evolution& o = list[j];
                if (!used[j] && o.method != e.method && base(o.method) == b
                    && std::tie(o.level, o.item, o.move, o.species, o.beauty) == std::tie(e.level, e.item, e.move, e.species, e.beauty))
                {
                    used[j] = true;
                    e.method = b;
                    break;
                }
            }
        const std::string text = describeEvolution(d, e);
        if (std::find(texts.begin(), texts.end(), text) == texts.end())
            texts.push_back(text);
    }
    std::string out;
    for (size_t i = 0; i < texts.size(); i++)
        out += (i ? " oder " : "") + texts[i];
    return out;
}

std::string genderText(int g)
{
    if (g == 255) return "geschlechtslos";
    if (g == 0) return "nur ♂";
    if (g == 254) return "nur ♀";
    // Anteil ♀ in Gen 4: Wert/256, auf die üblichen Stufen gerundet (31 → 12,5 %, 127 → 50 % …)
    const double female = (g + 1) * 100.0 / 256.0;
    auto pct = [](double v) {
        char buf[16];
        std::snprintf(buf, sizeof buf, "%.1f", v);
        std::string s = buf;
        if (s.size() > 2 && s.compare(s.size() - 2, 2, ".0") == 0) s.erase(s.size() - 2);
        std::replace(s.begin(), s.end(), '.', ',');
        return s + " %";
    };
    return pct(100.0 - female) + " ♂ · " + pct(female) + " ♀";
}

std::vector<EncounterPlace> encounterPlaces(const GameData& data, int species)
{
    std::vector<EncounterPlace> out;
    if (species <= 0 || species > data.speciesCount())
        return out;

    static const std::map<std::string, std::string> LABEL = {
        {"surf", "Surfen"}, {"oldRod", "Angel"}, {"goodRod", "Profiangel"}, {"superRod", "Superangel"},
        {"swarm", "Schwarm"}, {"radar", "Pokéradar"}, {"dualSlot", "GBA-Slot"},
        // Gen 5
        {"darkGrass", "Dunkles Gras"}, {"shakingGrass", "Raschelndes Gras"}, {"surfRipple", "Surfen (Blasen)"},
        {"superRodRipple", "Superangel (Blasen)"},
    };
    static const std::vector<std::string> ORDER = {"grass", "darkGrass", "shakingGrass", "surf", "surfRipple", "oldRod",
                                                   "goodRod", "superRod", "superRodRipple", "swarm", "radar", "dualSlot"};
    static const std::map<std::string, std::string> SEASON = {
        {"spring", "Frühling"}, {"summer", "Sommer"}, {"autumn", "Herbst"}, {"winter", "Winter"},
    };

    // Ort+Teilbereich → (Methode, Tabelle) → Einträge (Reihenfolge der ersten Nennung behalten).
    // Je Tabelle eine eigene Zeile: Route 204 hat z. B. zwei Tabellen (Süd/Nord) mit eigenen Wahrscheinlichkeiten.
    using MethodKey = std::pair<std::string, int>;
    std::vector<std::pair<int, std::string>> places;
    std::map<std::pair<int, std::string>, std::map<MethodKey, std::vector<const WildEncounter*>>> byPlace;
    for (const WildEncounter& w : data.species[species].wild)
    {
        const auto key = std::make_pair(w.location, w.area);
        if (!byPlace.count(key))
            places.push_back(key);
        const bool grass = w.method == "morning" || w.method == "day" || w.method == "night";
        byPlace[key][{grass ? "grass" : w.method, w.table}].push_back(&w);
    }

    for (const auto& key : places)
    {
        EncounterPlace place;
        place.location = key.first >= 0 && key.first < int(data.locations.size()) ? data.locations[key.first].de : "?";
        place.area = key.second;
        for (const std::string& method : ORDER)
        for (auto it = byPlace[key].begin(); it != byPlace[key].end(); ++it)
        {
            if (it->first.first != method)
                continue;
            EncounterRow row;
            row.label = method == "grass" ? "Gras" : LABEL.at(method);
            int lo = 0, hi = 0;
            std::string detail;
            for (const WildEncounter* w : it->second)
            {
                if (w->minLevel > 0)
                {
                    lo = lo ? std::min(lo, w->minLevel) : w->minLevel;
                    hi = std::max(hi, w->maxLevel);
                }
                if (w->percent >= 0)
                {
                    if (!detail.empty()) detail += " · ";
                    // Tageszeit (Platin-Gras) bzw. Jahreszeit (Gen 5)
                    if (w->method == "morning" || w->method == "day" || w->method == "night")
                        detail += (w->method == "morning" ? "morgens " : w->method == "day" ? "tags " : "nachts ");
                    if (auto s = SEASON.find(w->season); s != SEASON.end())
                        detail += s->second + " ";
                    detail += std::to_string(w->percent) + " %";
                }
            }
            if (method == "swarm") detail = "bei einem Schwarm";
            if (method == "radar") detail = "mit Pokéradar";
            if (method == "dualSlot") detail = "mit GBA-Spiel im Slot";
            row.detail = detail;
            if (lo)
                row.levels = lo == hi ? "Lv. " + std::to_string(lo) : "Lv. " + std::to_string(lo) + "–" + std::to_string(hi);
            // gleiche Zeile aus einer zweiten Tabelle (z. B. Schwarm ohne Level) nicht doppelt zeigen
            const bool duplicate = std::any_of(place.rows.begin(), place.rows.end(), [&](const EncounterRow& r) {
                return r.label == row.label && r.detail == row.detail && r.levels == row.levels;
            });
            if (!duplicate)
                place.rows.push_back(std::move(row));
        }
        out.push_back(std::move(place));
    }
    return out;
}

const std::vector<int>& eggMoves(const GameData& data, int species)
{
    int id = species;
    for (int guard = 0; guard < 5 && data.species[id].learnset.egg.empty(); guard++)
    {
        const int pre = preEvolution(data, id);
        if (!pre)
            break;
        id = pre;
    }
    return data.species[id].learnset.egg;
}

} // namespace nuzlocke
