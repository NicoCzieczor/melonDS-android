// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/rom_data.h"
#include "nuzlocke/core/game_data.h"
#include "nuzlocke/core/nds_rom.h"

#include <algorithm>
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
    return a.stats == b.stats && a.types == b.types && a.abilities == b.abilities && a.catchRate == b.catchRate
        && a.baseExp == b.baseExp && a.gender == b.gender && a.growth == b.growth && a.eggGroups == b.eggGroups;
}

// ── Wilde Pokémon (wie Hub rando.js readWild + rando-state.js wildTable) ──
struct Slot { int id, min, max; };
struct WildRow { int id, percent, min, max; };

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

// Eine Begegnungstabelle (424 Byte) → Methode → Liste, Reihenfolge der Methoden wie in der Karte
std::vector<std::pair<std::string, std::vector<WildRow>>> wildTable(ByteView t)
{
    std::vector<std::pair<std::string, std::vector<WildRow>>> out;
    if (t.size < 0x1A8)
        return out;
    auto sp = [&](size_t o) { const uint32_t v = u32(t, o); return v >= 1 && v <= 493 ? int(v) : 0; };
    static const std::vector<int> LAND = {20, 20, 10, 10, 10, 10, 5, 5, 4, 4, 1, 1};
    static const std::vector<int> WATER = {60, 30, 5, 4, 1}, RODS = {40, 40, 15, 4, 1};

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
        out.emplace_back("morning", rateTable(land, LAND));
        out.emplace_back("day", rateTable(withTime(0x6C), LAND));
        out.emplace_back("night", rateTable(withTime(0x74), LAND));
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
    water(0xCC, WATER, "surf");
    water(0x124, WATER, "oldRod");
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

std::string wildKey(const std::vector<WildEncounter>& list)
{
    std::multiset<std::string> keys;
    for (const auto& w : list)
        keys.insert(std::to_string(w.location) + "|" + w.area + "|" + std::to_string(w.table) + "|" + w.method + "|"
                    + std::to_string(w.percent) + "|" + std::to_string(w.minLevel) + "|" + std::to_string(w.maxLevel));
    std::string out;
    for (const auto& k : keys)
        out += k + ";";
    return out;
}

} // namespace

uint64_t romDataFingerprint(const uint8_t* romData, size_t size)
{
    NdsRom rom(romData, size);
    if (!rom.valid())
        return 0;
    // FNV-1a über Spielcode und die gelesenen Dateien (≈ 250 KB, unter 1 ms)
    uint64_t h = 1469598103934665603ull;
    auto add = [&](const uint8_t* p, size_t n) {
        for (size_t i = 0; i < n; i++)
            h = (h ^ p[i]) * 1099511628211ull;
    };
    const std::string code = rom.gameCode();
    add(reinterpret_cast<const uint8_t*>(code.data()), code.size());
    for (const char* path : {FILE_PERSONAL, FILE_LEARNSETS, FILE_EVOLUTIONS, FILE_MOVES, FILE_ENCOUNTERS})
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
    if (code.compare(0, 3, "CPU") != 0)
        return fail("Nur Platin wird aus der ROM gelesen (Spielcode " + code + ")");

    const auto personal = narcMembers(rom.file(FILE_PERSONAL));
    const auto learnsets = narcMembers(rom.file(FILE_LEARNSETS));
    const auto evolutions = narcMembers(rom.file(FILE_EVOLUTIONS));
    const auto moves = narcMembers(rom.file(FILE_MOVES));
    const auto encounters = narcMembers(rom.file(FILE_ENCOUNTERS));
    if (personal.size() < 508 || learnsets.size() < 508 || evolutions.size() < 494 || moves.size() < 468)
        return fail("Platin-Dateien in der ROM fehlen oder sind unvollständig");

    auto d = std::make_unique<GameData>(original);
    RomDataReport rep;
    rep.gameCode = code;

    // Pokémon
    for (int id = 1; id <= d->speciesCount() && id < int(personal.size()); id++)
    {
        SpeciesInfo& s = d->species[id];
        const SpeciesInfo& o = original.species[id];
        applyPersonal(s, personal[id]);
        applyLearnset(s, learnsets[id]);
        s.evolutions = evolutionsFrom(evolutions[id]);
        if (!sameBattle(s, o)) rep.speciesChanged++;
        if (s.learnset.level != o.learnset.level || s.learnset.tm != [&] { auto t = o.learnset.tm; std::sort(t.begin(), t.end()); return t; }())
            rep.learnsetsChanged++;
        if (!sameEvolutions(s.evolutions, o.evolutions)) rep.evolutionsChanged++;
        // Formen ohne eigene Werte übernehmen die (neuen) Werte der Grundform, nur ihr Typ bleibt eigen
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

    // Wilde Pokémon: welche Tabelle zu welchem Ort gehört, steht in den Originaldaten (aus der Hub-Karte)
    if (!encounters.empty())
    {
        std::vector<std::tuple<int, std::string, int>> tables;   // (Ort, Teilbereich, Tabelle) in Original-Reihenfolge
        for (int id = 1; id <= original.speciesCount(); id++)
            for (const WildEncounter& w : original.species[id].wild)
                if (w.table >= 0 && std::find(tables.begin(), tables.end(), std::make_tuple(w.location, w.area, w.table)) == tables.end())
                    tables.emplace_back(w.location, w.area, w.table);
        std::stable_sort(tables.begin(), tables.end(), [](const auto& a, const auto& b) { return std::get<0>(a) < std::get<0>(b); });

        for (int id = 1; id <= d->speciesCount(); id++)
            d->species[id].wild.clear();
        for (const auto& [loc, area, t] : tables)
        {
            if (t >= int(encounters.size()))
                continue;
            for (const auto& [method, rows] : wildTable(encounters[t]))
                for (const WildRow& r : rows)
                    if (r.id >= 1 && r.id <= d->speciesCount())
                        d->species[r.id].wild.push_back({loc, area, t, method, r.percent, r.min, r.max});
        }
        for (int id = 1; id <= d->speciesCount(); id++)
            if (wildKey(d->species[id].wild) != wildKey(original.species[id].wild))
                rep.wildChanged++;
    }

    if (report)
        *report = rep;
    return d;
}

} // namespace nuzlocke
