// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/rom_data.h"
#include "nuzlocke/core/game_data.h"
#include "nuzlocke/core/games.h"
#include "nuzlocke/core/nds_rom.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <tuple>

namespace nuzlocke {

namespace {

uint16_t u16(ByteView b, size_t o) { return o + 1 < b.size ? uint16_t(b.data[o] | (b.data[o + 1] << 8)) : 0; }
uint32_t u32(ByteView b, size_t o)
{
    return o + 3 < b.size ? uint32_t(b.data[o] | (b.data[o + 1] << 8) | (b.data[o + 2] << 16) | (uint32_t(b.data[o + 3]) << 24)) : 0;
}

// ═══ Gemeinsam für alle Spiele ═══

bool sameEvolutions(const std::vector<Evolution>& a, const std::vector<Evolution>& b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); i++)
        if (std::tie(a[i].to, a[i].method, a[i].level, a[i].item, a[i].move, a[i].species, a[i].beauty)
            != std::tie(b[i].to, b[i].method, b[i].level, b[i].item, b[i].move, b[i].species, b[i].beauty))
            return false;
    return true;
}

bool sameBattle(const BattleData& a, const BattleData& b)
{
    return a.stats == b.stats && a.types == b.types && a.abilities == b.abilities && a.hiddenAbility == b.hiddenAbility
        && a.catchRate == b.catchRate && a.baseExp == b.baseExp && a.gender == b.gender && a.growth == b.growth
        && a.eggGroups == b.eggGroups;
}

bool sameLearnset(const BattleData& a, const BattleData& b)
{
    auto sorted = [](std::vector<int> t) { std::sort(t.begin(), t.end()); return t; };
    return a.learnset.level == b.learnset.level && sorted(a.learnset.tm) == sorted(b.learnset.tm);
}

// Formen ohne eigene Werte übernehmen die (neuen) Werte der Grundform, nur ihr Typ bleibt eigen
void copyBaseToLookForms(SpeciesInfo& s, const SpeciesInfo& o)
{
    for (FormInfo& f : s.forms)
        if (f.look)
        {
            const std::vector<int> types = f.types;
            const bool ownTypes = f.types != o.types;
            static_cast<BattleData&>(f) = static_cast<const BattleData&>(s);
            if (ownTypes)
                f.types = types;
        }
}

struct Slot { int id, min, max; };
struct WildRow { int id, percent, min, max; };

// Plätze einer Methode → je Art Anteil in Prozent und Level-Spanne (wie Hub rando-state.js wildTable)
std::vector<WildRow> rateTable(const std::vector<Slot>& slots, const std::vector<int>& rates)
{
    std::vector<WildRow> out;
    for (size_t i = 0; i < slots.size() && i < rates.size(); i++)
    {
        const Slot& s = slots[i];
        if (!s.id)
            continue;
        auto it = std::find_if(out.begin(), out.end(), [&](const WildRow& r) { return r.id == s.id; });
        if (it == out.end())
            out.push_back({s.id, rates[i], s.min, s.max});
        else
        {
            it->percent += rates[i];
            it->min = std::min(it->min, s.min);
            it->max = std::max(it->max, s.max);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const WildRow& a, const WildRow& b) { return a.percent > b.percent; });
    return out;
}

const std::vector<int> LAND_RATES = {20, 20, 10, 10, 10, 10, 5, 5, 4, 4, 1, 1};
const std::vector<int> WATER_RATES = {60, 30, 5, 4, 1};

const char* const SEASONS[] = {"spring", "summer", "autumn", "winter"};

// Fundorte vergleichbar machen (Reihenfolge egal). seasonal: Tabellen mit Jahreszeiten – ein Eintrag ohne Jahreszeit
// gilt dort das ganze Jahr und zählt wie vier einzelne (die Originaldaten schreiben ihn je nach der anderen Edition
// mal so, mal so).
std::string wildKey(const std::vector<WildEncounter>& list, const std::set<int>& seasonal = {})
{
    std::multiset<std::string> keys;
    for (const auto& w : list)
    {
        const std::string head = std::to_string(w.location) + "|" + w.area + "|" + std::to_string(w.table) + "|" + w.method
                                 + "|" + std::to_string(w.percent) + "|" + std::to_string(w.minLevel) + "|"
                                 + std::to_string(w.maxLevel) + "|";
        if (w.season.empty() && seasonal.count(w.table))
            for (const char* s : SEASONS)
                keys.insert(head + s);
        else
            keys.insert(head + w.season);
    }
    std::string out;
    for (const auto& k : keys)
        out += k + ";";
    return out;
}

// Welche Begegnungstabelle zu welchem Ort gehört, ändert kein Randomizer – das steht in den Originaldaten
// (Platin: aus der Hub-Karte, S2/W2: aus den Zonen). (Ort, Teilbereich, Tabelle) nach Ort sortiert.
std::vector<std::tuple<int, std::string, int>> wildTables(const GameData& original)
{
    std::vector<std::tuple<int, std::string, int>> tables;
    for (int id = 1; id <= original.speciesCount(); id++)
        for (const WildEncounter& w : original.species[id].wild)
            if (w.table >= 0 && std::find(tables.begin(), tables.end(), std::make_tuple(w.location, w.area, w.table)) == tables.end())
                tables.emplace_back(w.location, w.area, w.table);
    std::stable_sort(tables.begin(), tables.end(), [](const auto& a, const auto& b) { return std::get<0>(a) < std::get<0>(b); });
    return tables;
}

// ═══ Platin ═══
// Dateien und Formate wie Hub Bosse/rando.js; geprüft: Die Original-ROM ergibt exakt die pret-Daten.

// ROM zählt „???“ als Typ 9 mit; bei uns ist ??? die 17 (hinter Unlicht), alles ab Feuer eins tiefer
int typeFromRom(int t) { return t == 9 ? 17 : t >= 10 ? t - 1 : t; }

// Formen mit eigenen Werten stehen hinter den 496 Arten-Einträgen, in dieser Reihenfolge (geprüft an der Original-ROM)
struct RomForm { int index; int species; const char* key; };
const RomForm ROM_FORMS[] = {
    {496, 386, "attack"}, {497, 386, "defense"}, {498, 386, "speed"},
    {499, 413, "sandy"}, {500, 413, "trash"},
    {501, 487, "origin"}, {502, 492, "sky"},
    {503, 479, "heat"}, {504, 479, "wash"}, {505, 479, "frost"}, {506, 479, "fan"}, {507, 479, "mow"},
};

// Entwicklungs-Methoden in Spiel-Reihenfolge (pret generated/evolution_methods.txt) und was der Wert bedeutet
const char* EVO_METHODS[] = {
    "none", "level_happiness", "level_happiness_day", "level_happiness_night", "level", "trade", "trade_with_held_item",
    "use_item", "level_atk_gt_def", "level_atk_eq_def", "level_atk_lt_def", "level_pid_low", "level_pid_high",
    "level_ninjask", "level_shedinja", "level_beauty", "use_item_male", "use_item_female", "level_with_held_item_day",
    "level_with_held_item_night", "level_know_move", "level_species_in_party", "level_male", "level_female",
    "level_magnetic_field", "level_moss_rock", "level_ice_rock",
};

// Die Dateien, aus denen gelesen wird
const char* const FILE_PERSONAL = "poketool/personal/pl_personal.narc";
const char* const FILE_LEARNSETS = "poketool/personal/wotbl.narc";
const char* const FILE_EVOLUTIONS = "poketool/personal/evo.narc";
const char* const FILE_MOVES = "poketool/waza/pl_waza_tbl.narc";
const char* const FILE_ENCOUNTERS = "fielddata/encountdata/pl_enc_data.narc";

void applyPersonal(BattleData& b, ByteView p)
{
    if (p.size < 44)
        return;
    const uint8_t* e = p.data;
    b.stats = {e[0], e[1], e[2], e[4], e[5], e[3]};   // ROM: KP Ang Vert Init SpAng SpVert
    b.types = {typeFromRom(e[6])};
    if (typeFromRom(e[7]) != b.types[0])
        b.types.push_back(typeFromRom(e[7]));
    b.catchRate = e[8];
    b.baseExp = e[9];
    const uint16_t ev = u16(p, 10);   // je 2 Bit: KP, Ang, Vert, Init, SpAng, SpVert
    b.evYield = {ev & 3, (ev >> 2) & 3, (ev >> 4) & 3, (ev >> 8) & 3, (ev >> 10) & 3, (ev >> 6) & 3};
    b.heldItems.clear();
    for (int o : {12, 14})
        if (u16(p, o))
            b.heldItems.push_back(u16(p, o));
    b.gender = e[16];
    b.hatchCycles = e[17];
    b.friendship = e[18];
    b.growth = e[19];
    b.eggGroups = {e[20]};
    if (e[21] != e[20])
        b.eggGroups.push_back(e[21]);
    b.abilities = {e[22]};
    if (e[23] && e[23] != e[22])
        b.abilities.push_back(e[23]);
    b.learnset.tm.clear();
    for (int i = 0; i < 100; i++)
        if (e[28 + (i >> 3)] & (1 << (i & 7)))
            b.learnset.tm.push_back(i);
}

void applyLearnset(BattleData& b, ByteView w)
{
    b.learnset.level.clear();
    for (size_t o = 0; o + 1 < w.size; o += 2)
    {
        const uint16_t v = u16(w, o);
        if (v == 0xFFFF)
            break;
        b.learnset.level.emplace_back(v >> 9, v & 0x1FF);
    }
}

std::vector<Evolution> evolutionsFrom(ByteView e)
{
    std::vector<Evolution> out;
    for (size_t o = 0; o + 5 < e.size; o += 6)
    {
        const uint16_t m = u16(e, o), param = u16(e, o + 2), to = u16(e, o + 4);
        if (!m || m >= std::size(EVO_METHODS))
            continue;
        Evolution ev;
        ev.method = EVO_METHODS[m];
        ev.to = to;
        const std::string& k = ev.method;
        if (k == "use_item" || k == "use_item_male" || k == "use_item_female" || k == "trade_with_held_item"
            || k == "level_with_held_item_day" || k == "level_with_held_item_night")
            ev.item = param;
        else if (k == "level_know_move")
            ev.move = param;
        else if (k == "level_species_in_party")
            ev.species = param;
        else if (k == "level_beauty")
            ev.beauty = param;
        else if (k.rfind("level", 0) == 0 && k != "level_happiness" && k != "level_happiness_day" && k != "level_happiness_night"
                 && k != "level_magnetic_field" && k != "level_moss_rock" && k != "level_ice_rock")
            ev.level = param;
        out.push_back(std::move(ev));
    }
    return out;
}

// Eine Begegnungstabelle (424 Byte) → Methode → Liste, Reihenfolge der Methoden wie in der Karte
// (wie Hub rando.js readWild + rando-state.js wildTable)
std::vector<std::pair<std::string, std::vector<WildRow>>> wildTable(ByteView t)
{
    std::vector<std::pair<std::string, std::vector<WildRow>>> out;
    if (t.size < 0x1A8)
        return out;
    auto sp = [&](size_t o) { const uint32_t v = u32(t, o); return v >= 1 && v <= 493 ? int(v) : 0; };
    static const std::vector<int> RODS = {40, 40, 15, 4, 1};

    if (u32(t, 0))
    {
        std::vector<Slot> land;
        for (int i = 0; i < 12; i++)
        {
            const int lv = int(u32(t, 4 + i * 8) & 0xFF);
            land.push_back({sp(8 + i * 8), lv, lv});
        }
        // Morgens = Grundtabelle; tagsüber/nachts ersetzen die Plätze 3 und 4
        auto withTime = [&](size_t off) {
            std::vector<Slot> s = land;
            for (int i = 0; i < 2; i++)
                if (sp(off + i * 4))
                    s[2 + i].id = sp(off + i * 4);
            return s;
        };
        out.emplace_back("morning", rateTable(land, LAND_RATES));
        out.emplace_back("day", rateTable(withTime(0x6C), LAND_RATES));
        out.emplace_back("night", rateTable(withTime(0x74), LAND_RATES));
    }
    auto water = [&](size_t o, const std::vector<int>& rates, const char* name) {
        if (!u32(t, o))
            return;
        std::vector<Slot> s;
        for (int i = 0; i < 5; i++)
            s.push_back({sp(o + 8 + i * 8), t.data[o + 5 + i * 8], t.data[o + 4 + i * 8]});
        auto rows = rateTable(s, rates);
        if (!rows.empty())
            out.emplace_back(name, rows);
    };
    water(0xCC, WATER_RATES, "surf");
    water(0x124, WATER_RATES, "oldRod");
    water(0x150, RODS, "goodRod");
    water(0x17C, RODS, "superRod");
    auto ids = [&](size_t o, int n, const char* name) {
        std::vector<WildRow> rows;
        for (int i = 0; i < n; i++)
        {
            const int id = sp(o + i * 4);
            if (id && std::none_of(rows.begin(), rows.end(), [&](const WildRow& r) { return r.id == id; }))
                rows.push_back({id, -1, 0, 0});
        }
        if (!rows.empty())
            out.emplace_back(name, rows);
    };
    ids(0x64, 2, "swarm");
    ids(0x7C, 4, "radar");
    ids(0xA4, 10, "dualSlot");
    return out;
}

std::unique_ptr<GameData> fromRomPlatinum(const GameData& original, const NdsRom& rom, RomDataReport& rep, std::string& error)
{
    const auto personal = narcMembers(rom.file(FILE_PERSONAL));
    const auto learnsets = narcMembers(rom.file(FILE_LEARNSETS));
    const auto evolutions = narcMembers(rom.file(FILE_EVOLUTIONS));
    const auto moves = narcMembers(rom.file(FILE_MOVES));
    const auto encounters = narcMembers(rom.file(FILE_ENCOUNTERS));
    if (personal.size() < 508 || learnsets.size() < 508 || evolutions.size() < 494 || moves.size() < 468)
    {
        error = "Platin-Dateien in der ROM fehlen oder sind unvollständig";
        return nullptr;
    }

    auto d = std::make_unique<GameData>(original);

    // Pokémon
    for (int id = 1; id <= d->speciesCount() && id < int(personal.size()); id++)
    {
        SpeciesInfo& s = d->species[id];
        const SpeciesInfo& o = original.species[id];
        applyPersonal(s, personal[id]);
        applyLearnset(s, learnsets[id]);
        s.evolutions = evolutionsFrom(evolutions[id]);
        if (!sameBattle(s, o)) rep.speciesChanged++;
        if (!sameLearnset(s, o)) rep.learnsetsChanged++;
        if (!sameEvolutions(s.evolutions, o.evolutions)) rep.evolutionsChanged++;
        copyBaseToLookForms(s, o);
    }
    for (const RomForm& rf : ROM_FORMS)
    {
        if (rf.index >= int(personal.size()))
            continue;
        for (FormInfo& f : d->species[rf.species].forms)
            if (f.key == rf.key && !f.look)
            {
                applyPersonal(f, personal[rf.index]);
                applyLearnset(f, learnsets[rf.index]);
            }
    }

    // Attacken
    for (int id = 1; id < int(d->moves.size()) && id < int(moves.size()); id++)
    {
        ByteView w = moves[id];
        if (w.size < 16)
            continue;
        MoveInfo& m = d->moves[id];
        const MoveInfo before = m;
        m.category = w.data[2] == 0 ? MoveCategory::Physical : w.data[2] == 1 ? MoveCategory::Special : MoveCategory::Status;
        m.varPower = m.category != MoveCategory::Status && w.data[3] == 1;
        m.power = m.varPower ? 0 : w.data[3];
        m.type = typeFromRom(w.data[4]);
        m.accuracy = w.data[5];
        m.pp = w.data[6];
        m.effectChance = w.data[7];
        m.priority = int8_t(w.data[10]);
        if (std::tie(m.category, m.varPower, m.power, m.type, m.accuracy, m.pp, m.effectChance, m.priority)
            != std::tie(before.category, before.varPower, before.power, before.type, before.accuracy, before.pp, before.effectChance, before.priority))
            rep.movesChanged++;
    }

    // Wilde Pokémon
    if (!encounters.empty())
    {
        for (int id = 1; id <= d->speciesCount(); id++)
            d->species[id].wild.clear();
        for (const auto& [loc, area, t] : wildTables(original))
        {
            if (t >= int(encounters.size()))
                continue;
            for (const auto& [method, rows] : wildTable(encounters[t]))
                for (const WildRow& r : rows)
                    if (r.id >= 1 && r.id <= d->speciesCount())
                        d->species[r.id].wild.push_back({loc, area, t, method, r.percent, r.min, r.max, ""});
        }
        for (int id = 1; id <= d->speciesCount(); id++)
            if (wildKey(d->species[id].wild) != wildKey(original.species[id].wild))
                rep.wildChanged++;
    }
    return d;
}

// ═══ Schwarz 2 / Weiß 2 (Gen 5) ═══
// Archive nach Nummer (pokebw2 include/constants/arc.h, Pfad a/<Hunderter>/<Zehner>/<Einer>), Formate aus pokebw2
// (pml_pokemon_personal.h, pml_evolution.h, tools/data/move_data.py, encounter_data.py) und PKHeX (Nummern der
// Entwicklungsarten). Geprüft: Die deutsche Weiß-2-ROM ergibt exakt b2w2-original.json (nuzlocke_check … rom).
const char* const B2W2_PERSONAL = "a/0/1/6";     // ARCID_PERSONAL: PersonalData, 76 Byte je Art; Formen dahinter
const char* const B2W2_LEARNSETS = "a/0/1/8";    // ARCID_LEARNSETS: (u16 Attacke, u16 Level) …, Ende 0xFFFF/0xFFFF
const char* const B2W2_EVOLUTIONS = "a/0/1/9";   // ARCID_EVOLUTIONS: 7 × (u16 Art, u16 Wert, u16 Ziel)
const char* const B2W2_MOVES = "a/0/2/1";        // ARCID_MOVE_INFO: 36 Byte je Attacke
const char* const B2W2_ENCOUNTERS = "a/1/2/7";   // ARCID_ENCOUNTDATA: 232 Byte je Tabelle, 4 × 232 mit Jahreszeiten

// Entwicklungsarten in Spiel-Reihenfolge (Gen 5 = PKHeX EvolutionType 0–27; gegenüber Platin ist der Tausch gegen eine
// bestimmte Art an Stelle 7 neu, alles dahinter eins weiter)
const char* EVO_METHODS_GEN5[] = {
    "none", "level_happiness", "level_happiness_day", "level_happiness_night", "level", "trade", "trade_with_held_item",
    "trade_with_species", "use_item", "level_atk_gt_def", "level_atk_eq_def", "level_atk_lt_def", "level_pid_low",
    "level_pid_high", "level_ninjask", "level_shedinja", "level_beauty", "use_item_male", "use_item_female",
    "level_with_held_item_day", "level_with_held_item_night", "level_know_move", "level_species_in_party", "level_male",
    "level_female", "level_magnetic_field", "level_moss_rock", "level_ice_rock",
};

// Wertebereiche der Daten – kaputte oder seltsam randomisierte ROMs dürfen keinen Index ins Leere erzeugen
struct Limits
{
    int types, growth, eggGroups, abilities, items, moves, species;
    explicit Limits(const GameData& d)
        : types(int(d.types.size())), growth(int(std::min(d.growthRates.size(), d.expTables.size()))),
          eggGroups(int(d.eggGroups.size())), abilities(int(d.abilities.size())), items(int(d.items.size())),
          moves(d.moveCount()), species(d.speciesCount()) {}
};

// TM-Bit im Spiel → Index in GameData::machines, -1 = unbekannt. Die Bits laufen TM01–TM95, dann VM01–VM06
// (pokebw2 pml_item.c PML_ItemGetTMBitMask – anders als die Item-Reihenfolge TM01–TM92, VM, TM93–TM95)
std::vector<int> machineBits5(const GameData& d)
{
    std::vector<int> out;
    auto find = [&](const char* prefix, int n) {
        char a[8], b[8];
        std::snprintf(a, sizeof a, "%s%02d", prefix, n);
        std::snprintf(b, sizeof b, "VM%02d", n);   // VM = deutsche Schreibweise der HM
        for (size_t i = 0; i < d.machines.size(); i++)
            if (d.machines[i].name == a || (prefix[0] == 'H' && d.machines[i].name == b))
                return int(i);
        return -1;
    };
    for (int i = 0; i < 101; i++)
        out.push_back(i < 95 ? find("TM", i + 1) : find("HM", i - 94));
    return out;
}

void applyPersonal5(BattleData& b, ByteView p, const Limits& lim, const std::vector<int>& tmIndex)
{
    if (p.size < 76)
        return;
    const uint8_t* e = p.data;
    b.stats = {e[0], e[1], e[2], e[4], e[5], e[3]};   // ROM: KP Ang Vert Init SpAng SpVert
    if (e[6] < lim.types && e[7] < lim.types)        // Gen 5: Typen in Spiel-Reihenfolge, kein „???“
    {
        b.types = {e[6]};
        if (e[7] != e[6])
            b.types.push_back(e[7]);
    }
    b.catchRate = e[8];
    const uint16_t ev = u16(p, 10);   // je 2 Bit: KP, Ang, Vert, Init, SpAng, SpVert
    b.evYield = {ev & 3, (ev >> 2) & 3, (ev >> 4) & 3, (ev >> 8) & 3, (ev >> 10) & 3, (ev >> 6) & 3};
    // 50 % · 5 % · 1 % (leere Plätze 0, hinten abgeschnitten – wie die Originaldaten)
    b.heldItems.clear();
    for (int o : {12, 14, 16})
        b.heldItems.push_back(u16(p, o) < lim.items ? u16(p, o) : 0);
    while (!b.heldItems.empty() && !b.heldItems.back())
        b.heldItems.pop_back();
    b.gender = e[18];
    b.hatchCycles = e[19];
    b.friendship = e[20];
    if (e[21] < lim.growth)
        b.growth = e[21];
    if (e[22] < lim.eggGroups && e[23] < lim.eggGroups)
    {
        b.eggGroups = {e[22]};
        if (e[23] != e[22])
            b.eggGroups.push_back(e[23]);
    }
    b.abilities.clear();
    for (int a : {e[24], e[25]})
        if (a && a < lim.abilities && std::find(b.abilities.begin(), b.abilities.end(), a) == b.abilities.end())
            b.abilities.push_back(a);
    b.hiddenAbility = e[26] < lim.abilities ? e[26] : 0;
    b.baseExp = u16(p, 34);
    b.heightDm = u16(p, 36);
    b.weightHg = u16(p, 38);
    b.learnset.tm.clear();
    for (size_t i = 0; i < tmIndex.size(); i++)
        if (tmIndex[i] >= 0 && (u32(p, 40 + (i / 32) * 4) >> (i % 32) & 1))
            b.learnset.tm.push_back(tmIndex[i]);
    std::sort(b.learnset.tm.begin(), b.learnset.tm.end());
}

void applyLearnset5(BattleData& b, ByteView w, const Limits& lim)
{
    b.learnset.level.clear();
    for (size_t o = 0; o + 3 < w.size; o += 4)
    {
        const uint16_t move = u16(w, o), level = u16(w, o + 2);
        if (move == 0xFFFF && level == 0xFFFF)
            break;
        if (move >= 1 && move <= lim.moves)
            b.learnset.level.emplace_back(level, move);
    }
}

std::vector<Evolution> evolutionsFrom5(ByteView e, const Limits& lim)
{
    std::vector<Evolution> out;
    for (size_t o = 0; o + 5 < e.size; o += 6)
    {
        const uint16_t m = u16(e, o), param = u16(e, o + 2), to = u16(e, o + 4);
        if (!m || m >= std::size(EVO_METHODS_GEN5) || !to || to > lim.species)
            continue;
        Evolution ev;
        ev.method = EVO_METHODS_GEN5[m];
        ev.to = to;
        // Wie gen-data-b2w2.mjs: der Wert ist ein Item, eine Attacke, eine Art – sonst (wenn nicht 0) ein Level
        const std::string& k = ev.method;
        if (k == "use_item" || k == "use_item_male" || k == "use_item_female" || k == "trade_with_held_item"
            || k == "level_with_held_item_day" || k == "level_with_held_item_night")
            ev.item = param;
        else if (k == "level_know_move")
            ev.move = param;
        else if (k == "level_species_in_party" || k == "trade_with_species")
            ev.species = param <= lim.species ? param : 0;
        else if (k == "level_beauty")
            ev.beauty = param;
        else
            ev.level = param;
        out.push_back(std::move(ev));
    }
    return out;
}

// Eine Begegnungstabelle → je Methode die Pokémon, mit Jahreszeit, wo sie über das Jahr wechseln. Aufbau je Jahreszeit
// (232 Byte): 8 Byte Raten, dann Plätze zu je 4 Byte (u16 Art | Form << 11, u8 Level min, u8 Level max): 12 Gras,
// 12 dunkles Gras, 12 raschelndes Gras, 5 Surfer, 5 Wasser mit Blasen, 5 Angel, 5 Angel an Blasen.
struct WildRow5 { std::string method; WildRow row; std::string season; };

std::vector<WildRow5> wildTable5(ByteView t, int speciesCount)
{
    std::vector<WildRow5> out;
    const size_t seasons = t.size == 4 * 0xE8 ? 4 : t.size >= 0xE8 ? 1 : 0;
    struct Group { const char* method; int count; const std::vector<int>* rates; };
    static const Group GROUPS[] = {
        {"grass", 12, &LAND_RATES}, {"darkGrass", 12, &LAND_RATES}, {"shakingGrass", 12, &LAND_RATES},
        {"surf", 5, &WATER_RATES}, {"surfRipple", 5, &WATER_RATES},
        {"superRod", 5, &WATER_RATES}, {"superRodRipple", 5, &WATER_RATES},
    };
    size_t offset = 8;
    for (const Group& g : GROUPS)
    {
        // je Jahreszeit die Liste der Pokémon
        std::vector<std::vector<WildRow>> per(seasons);
        for (size_t s = 0; s < seasons; s++)
        {
            std::vector<Slot> slots;
            for (int i = 0; i < g.count; i++)
            {
                const size_t o = s * 0xE8 + offset + size_t(i) * 4;
                const int id = u16(t, o) & 0x7FF;
                slots.push_back({id >= 1 && id <= speciesCount ? id : 0, t.data[o + 2], t.data[o + 3]});
            }
            per[s] = rateTable(slots, *g.rates);
        }
        offset += size_t(g.count) * 4;
        // Arten in der Reihenfolge, in der sie zuerst vorkommen
        std::vector<int> ids;
        for (const auto& rows : per)
            for (const WildRow& r : rows)
                if (std::find(ids.begin(), ids.end(), r.id) == ids.end())
                    ids.push_back(r.id);
        for (int id : ids)
        {
            std::vector<const WildRow*> at(seasons, nullptr);
            for (size_t s = 0; s < seasons; s++)
                for (const WildRow& r : per[s])
                    if (r.id == id)
                        at[s] = &r;
            auto same = [](const WildRow* a, const WildRow* b) {
                return a && b ? a->percent == b->percent && a->min == b->min && a->max == b->max : a == b;
            };
            const bool allYear = std::all_of(at.begin(), at.end(), [&](const WildRow* r) { return same(r, at[0]); });
            if (allYear)
                out.push_back({g.method, *at[0], ""});
            else
                for (size_t s = 0; s < seasons; s++)
                    if (at[s])
                        out.push_back({g.method, *at[s], SEASONS[s]});
        }
    }
    return out;
}

std::unique_ptr<GameData> fromRomB2W2(const GameData& original, const NdsRom& rom, RomDataReport& rep, std::string& error)
{
    const auto personal = narcMembers(rom.file(B2W2_PERSONAL));
    const auto learnsets = narcMembers(rom.file(B2W2_LEARNSETS));
    const auto evolutions = narcMembers(rom.file(B2W2_EVOLUTIONS));
    const auto moves = narcMembers(rom.file(B2W2_MOVES));
    const auto encounters = narcMembers(rom.file(B2W2_ENCOUNTERS));
    const int species = original.speciesCount();
    if (int(personal.size()) <= species || int(learnsets.size()) <= species || int(evolutions.size()) <= species
        || int(moves.size()) <= original.moveCount())
    {
        error = "S2/W2-Dateien in der ROM fehlen oder sind unvollständig";
        return nullptr;
    }

    auto d = std::make_unique<GameData>(original);
    const Limits lim(*d);
    const std::vector<int> tmIndex = machineBits5(*d);

    // Pokémon; Formen mit eigenen Werten liegen ab der Datei formFile (Feld 28) hinter den Arten:
    // Form n = formFile + n − 1, solange n < Anzahl Formen (Feld 32) – wie PML_PersonalGetDataID
    for (int id = 1; id <= species; id++)
    {
        SpeciesInfo& s = d->species[id];
        const SpeciesInfo& o = original.species[id];
        applyPersonal5(s, personal[id], lim, tmIndex);
        applyLearnset5(s, learnsets[id], lim);
        s.evolutions = evolutionsFrom5(evolutions[id], lim);
        copyBaseToLookForms(s, o);
        const int formFile = u16(personal[id], 28), formCount = personal[id].size > 32 ? personal[id].data[32] : 0;
        for (FormInfo& f : s.forms)
            if (!f.look && formFile && f.game < formCount && formFile + f.game - 1 < int(personal.size()))
            {
                applyPersonal5(f, personal[formFile + f.game - 1], lim, tmIndex);
                if (formFile + f.game - 1 < int(learnsets.size()))
                    applyLearnset5(f, learnsets[formFile + f.game - 1], lim);
            }
    }
    // Tausch gegen eine bestimmte Art (Laukaps ↔ Schnuthelm): Das Spiel nennt den Partner nicht – es ist die jeweils
    // andere Art mit dieser Entwicklungsart (wie gen-data-b2w2.mjs)
    {
        std::vector<int> traders;
        for (int id = 1; id <= species; id++)
            for (const Evolution& e : d->species[id].evolutions)
                if (e.method == "trade_with_species" && std::find(traders.begin(), traders.end(), id) == traders.end())
                    traders.push_back(id);
        if (traders.size() == 2)
            for (int i = 0; i < 2; i++)
                for (Evolution& e : d->species[traders[i]].evolutions)
                    if (e.method == "trade_with_species" && !e.species)
                        e.species = traders[1 - i];
    }
    for (int id = 1; id <= species; id++)
    {
        const SpeciesInfo& s = d->species[id];
        const SpeciesInfo& o = original.species[id];
        if (!sameBattle(s, o)) rep.speciesChanged++;
        if (!sameLearnset(s, o)) rep.learnsetsChanged++;
        if (!sameEvolutions(s.evolutions, o.evolutions)) rep.evolutionsChanged++;
    }

    // Attacken (pokebw2 tools/data/move_data.py)
    for (int id = 1; id <= d->moveCount() && id < int(moves.size()); id++)
    {
        ByteView w = moves[id];
        if (w.size < 36)
            continue;
        MoveInfo& m = d->moves[id];
        const MoveInfo before = m;
        if (w.data[0] < lim.types)
            m.type = w.data[0];
        m.category = w.data[2] == 1 ? MoveCategory::Physical : w.data[2] == 2 ? MoveCategory::Special : MoveCategory::Status;
        // Stärke 1 bei Schadensattacken = variabel (Rückkehr, Fußkick …)
        m.varPower = m.category != MoveCategory::Status && w.data[3] == 1;
        m.power = m.varPower ? 0 : w.data[3];
        m.accuracy = w.data[4] > 100 ? 0 : w.data[4];   // 101 = trifft immer
        m.pp = w.data[5];
        m.priority = int8_t(w.data[6]);
        // Effekt-Chance: Statusproblem, Zurückschrecken oder Statuswert-Änderung
        m.effectChance = std::max({int(w.data[10]), int(w.data[15]), int(w.data[27]), int(w.data[28]), int(w.data[29])});
        m.contact = u32(w, 32) & 1;   // MOVE_FLAG_CONTACT
        if (std::tie(m.category, m.varPower, m.power, m.type, m.accuracy, m.pp, m.effectChance, m.priority, m.contact)
            != std::tie(before.category, before.varPower, before.power, before.type, before.accuracy, before.pp,
                        before.effectChance, before.priority, before.contact))
            rep.movesChanged++;
    }

    // Wilde Pokémon: nur die Edition dieser ROM (die Originaldaten sind mit ihr geladen)
    if (!encounters.empty())
    {
        std::set<int> seasonal;
        for (size_t t = 0; t < encounters.size(); t++)
            if (encounters[t].size == 4 * 0xE8)
                seasonal.insert(int(t));
        for (int id = 1; id <= species; id++)
            d->species[id].wild.clear();
        for (const auto& [loc, area, t] : wildTables(original))
        {
            if (t >= int(encounters.size()))
                continue;
            for (const WildRow5& r : wildTable5(encounters[t], species))
                d->species[r.row.id].wild.push_back({loc, area, t, r.method, r.row.percent, r.row.min, r.row.max, r.season});
        }
        for (int id = 1; id <= species; id++)
            if (wildKey(d->species[id].wild, seasonal) != wildKey(original.species[id].wild, seasonal))
                rep.wildChanged++;
    }
    return d;
}

// Die Dateien, aus denen für das Spiel gelesen wird (leer = keins, das PokéHub aus der ROM liest)
std::vector<const char*> romFiles(const std::string& gameKey)
{
    if (gameKey == "platinum")
        return {FILE_PERSONAL, FILE_LEARNSETS, FILE_EVOLUTIONS, FILE_MOVES, FILE_ENCOUNTERS};
    if (gameKey == "black2" || gameKey == "white2")
        return {B2W2_PERSONAL, B2W2_LEARNSETS, B2W2_EVOLUTIONS, B2W2_MOVES, B2W2_ENCOUNTERS};
    return {};
}

} // namespace

uint64_t romDataFingerprint(const uint8_t* romData, size_t size)
{
    NdsRom rom(romData, size);
    if (!rom.valid())
        return 0;
    const std::string code = rom.gameCode();
    const auto files = romFiles(identifyGame(code).key);
    if (files.empty())
        return 0;
    // FNV-1a über Spielcode und die gelesenen Dateien (≈ 250 KB, unter 1 ms)
    uint64_t h = 1469598103934665603ull;
    auto add = [&](const uint8_t* p, size_t n) {
        for (size_t i = 0; i < n; i++)
            h = (h ^ p[i]) * 1099511628211ull;
    };
    add(reinterpret_cast<const uint8_t*>(code.data()), code.size());
    for (const char* path : files)
    {
        const ByteView f = rom.file(path);
        add(f.data, f.size);
        add(reinterpret_cast<const uint8_t*>(&f.size), sizeof f.size);
    }
    return h ? h : 1;
}

std::unique_ptr<GameData> gameDataFromRom(const GameData& original, const uint8_t* romData, size_t size,
                                          RomDataReport* report, std::string* error)
{
    auto fail = [&](const std::string& msg) -> std::unique_ptr<GameData> {
        if (error) *error = msg;
        return nullptr;
    };
    NdsRom rom(romData, size);
    if (!rom.valid())
        return fail("ROM-Dateisystem nicht lesbar");
    const std::string code = rom.gameCode();
    const GameId game = identifyGame(code);

    RomDataReport rep;
    rep.gameCode = code;
    std::string msg;
    std::unique_ptr<GameData> d;
    if (game.key == "platinum")
    {
        if (original.game != "platinum")
            return fail("Originaldaten passen nicht zur ROM (" + original.game + " statt Platin)");
        d = fromRomPlatinum(original, rom, rep, msg);
    }
    else if (game.key == "black2" || game.key == "white2")
    {
        // Die wilden Pokémon der Originaldaten müssen dieselbe Edition sein (S2 und W2 haben verschiedene)
        if (original.game != "b2w2" || (!original.variant.empty() && original.variant != game.key))
            return fail("Originaldaten passen nicht zur ROM (" + original.game + "/" + original.variant + " statt " + game.key + ")");
        d = fromRomB2W2(original, rom, rep, msg);
    }
    else
        return fail("Aus dieser ROM liest PokéHub keine Daten (Spielcode " + code + ")");
    if (!d)
        return fail(msg);
    if (report)
        *report = rep;
    return d;
}

std::string romDataSummary(const RomDataReport& rep)
{
    // „bei 490 Pokémon die Fundorte, bei 33 Pokémon die Entwicklungen“
    std::vector<std::string> parts;
    auto count = [](int n) { return "bei " + std::to_string(n) + " Pokémon die "; };
    if (rep.speciesChanged) parts.push_back(count(rep.speciesChanged) + "Werte, Typen oder Fähigkeiten");
    if (rep.learnsetsChanged) parts.push_back(count(rep.learnsetsChanged) + "Level-Attacken");
    if (rep.evolutionsChanged) parts.push_back(count(rep.evolutionsChanged) + "Entwicklungen");
    if (rep.wildChanged) parts.push_back(count(rep.wildChanged) + "Fundorte");
    if (rep.movesChanged) parts.push_back(std::to_string(rep.movesChanged) + " Attacken selbst (Typ, Stärke …)");
    std::string out;
    for (size_t i = 0; i < parts.size(); i++)
        out += (i ? ", " : "") + parts[i];
    return out;
}

} // namespace nuzlocke
