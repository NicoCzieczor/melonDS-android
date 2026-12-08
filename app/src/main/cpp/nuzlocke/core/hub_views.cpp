// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Übertragen aus desktop/PokeHubBridge.cpp (Phase 6d) – Texte, Reihenfolgen und Rundung bewusst gleich geblieben.

#include "nuzlocke/core/hub_views.h"

#include "nuzlocke/core/catch_calc.h"
#include "nuzlocke/core/damage_calc.h"
#include "nuzlocke/core/duo_client.h"
#include "nuzlocke/core/game_data.h"
#include "nuzlocke/core/locator.h"
#include "nuzlocke/core/pokedex.h"
#include "nuzlocke/core/run_state.h"
#include "nuzlocke/core/save_block.h"
#include "nuzlocke/core/type_calc.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>

namespace nuzlocke {
namespace views {

namespace {

// ── Eingaben nachsichtig lesen (wie QVariant::toInt/toBool/toString am Desktop) ─────────────────────────────────

const json* field(const json& j, const char* key)
{
    if (!j.is_object())
        return nullptr;
    const auto it = j.find(key);
    return it == j.end() ? nullptr : &*it;
}

long long toInt(const json& v)
{
    if (v.is_number_integer()) return v.get<long long>();
    if (v.is_number_float()) return std::llround(v.get<double>());   // QVariant rundet Kommazahlen
    if (v.is_boolean()) return v.get<bool>() ? 1 : 0;
    if (v.is_string())
    {
        const std::string& s = v.get_ref<const std::string&>();
        char* end = nullptr;
        const long long n = std::strtoll(s.c_str(), &end, 10);
        return end && *end == '\0' && !s.empty() ? n : 0;
    }
    return 0;
}

int getInt(const json& j, const char* key, int def = 0)
{
    const json* v = field(j, key);
    return v ? int(toInt(*v)) : def;
}

double getDouble(const json& j, const char* key, double def = 0)
{
    const json* v = field(j, key);
    if (!v) return def;
    if (v->is_number()) return v->get<double>();
    if (v->is_boolean()) return v->get<bool>() ? 1 : 0;
    if (v->is_string()) return std::strtod(v->get_ref<const std::string&>().c_str(), nullptr);
    return 0;
}

bool getBool(const json& j, const char* key, bool def = false)
{
    const json* v = field(j, key);
    if (!v) return def;
    if (v->is_boolean()) return v->get<bool>();
    if (v->is_number()) return v->get<double>() != 0;
    if (v->is_string())
    {
        const std::string s = foldText(v->get_ref<const std::string&>());
        return !s.empty() && s != "0" && s != "false";
    }
    return false;
}

std::string getString(const json& j, const char* key)
{
    const json* v = field(j, key);
    if (!v || v->is_null()) return {};
    if (v->is_string()) return v->get<std::string>();
    if (v->is_number_integer()) return std::to_string(v->get<long long>());
    if (v->is_boolean()) return v->get<bool>() ? "true" : "false";
    return v->dump();
}

const json& getObject(const json& j, const char* key)
{
    static const json empty = json::object();
    const json* v = field(j, key);
    return v && v->is_object() ? *v : empty;
}

// ── Texte ───────────────────────────────────────────────────────────────────────────────────────────────────────

std::string pad(long long v, int width)
{
    std::string s = std::to_string(v);
    if (int(s.size()) < width)
        s.insert(0, size_t(width) - s.size(), '0');
    return s;
}

std::string grouped(unsigned long long n)
{
    std::string s = std::to_string(n);
    for (int i = int(s.size()) - 3; i > 0; i -= 3)
        s.insert(size_t(i), ".");
    return s;
}

std::string join(const std::vector<std::string>& parts, const char* sep)
{
    std::string out;
    for (const std::string& p : parts)
    {
        if (p.empty())
            continue;
        if (!out.empty())
            out += sep;
        out += p;
    }
    return out;
}

std::string decimal1(int tenths, const char* unit)
{
    return formatDe(tenths / 10.0, 1) + " " + unit;
}

std::string dateText(const Pk4Date& d)
{
    return d.year ? pad(d.day, 2) + "." + pad(d.month, 2) + "." + std::to_string(d.year) : std::string();
}

// Statusproblem (Gen 4, u32 im Team-Teil): Bits 0–2 Schlafrunden, 3 Gift, 4 Verbrennung, 5 Eis, 6 Paralyse, 7 schwer vergiftet
std::string statusLabel(uint32_t s)
{
    if (s & 0x7) return "SLF";
    if (s & 0x88) return "GIF";
    if (s & 0x10) return "BRT";
    if (s & 0x20) return "GFR";
    if (s & 0x40) return "PAR";
    return {};
}

std::string speciesName(const GameData& d, int id)
{
    return id > 0 && id <= d.speciesCount() ? d.species[id].de : "#" + std::to_string(id);
}

std::string placeName(const GameData& d, int id)
{
    const NamePair* n = d.metLocation(id);
    return n ? n->de : std::string();
}

std::string itemName(const GameData& d, int id)
{
    return id > 0 && id < int(d.items.size()) ? d.items[id].de : std::string();
}

// Ball-Nummer → PokeAPI-Name fürs Bild („poke-ball“), aus der Ball-Liste des Fangrechners (gleich für alle Daten)
std::string ballKey(const GameData& d, int ball)
{
    static const std::vector<std::pair<int, std::string>> keys = [&d] {
        std::vector<std::pair<int, std::string>> out;
        CatchInput in;
        in.species = 1;
        if (d.speciesCount() > 0)
            for (const BallChance& b : catchChances(d, in))
                out.emplace_back(b.item, b.key);
        return out;
    }();
    for (const auto& [item, key] : keys)
        if (item == ball)
            return key;
    return {};
}

json typeList(const std::vector<int>& types)
{
    json out = json::array();
    for (int t : types)
        out.push_back(t);
    return out;
}

json groups(const TypeGroups& g)
{
    return {
        {"x4", typeList(g.x4)}, {"x2", typeList(g.x2)}, {"x1", typeList(g.x1)},
        {"x05", typeList(g.x05)}, {"x025", typeList(g.x025)}, {"x0", typeList(g.x0)},
    };
}

const char* categoryKey(MoveCategory c)
{
    return c == MoveCategory::Physical ? "phys" : c == MoveCategory::Special ? "spec" : "status";
}

// Eine Attacke für Listen: Name, Typ, Klasse, Stärke, Genauigkeit, AP (Anzeige-Texte schon fertig)
json moveEntry(const GameData& d, int id)
{
    if (id <= 0 || id >= int(d.moves.size()))
        return {{"id", id}, {"name", "?"}};
    const MoveInfo& m = d.moves[id];
    return {
        {"id", id},
        {"name", m.de},
        {"type", m.type},
        {"cat", categoryKey(m.category)},
        {"power", m.varPower ? std::string("var.") : m.power > 0 ? std::to_string(m.power) : std::string("—")},
        {"acc", m.accuracy > 0 ? std::to_string(m.accuracy) : std::string("—")},
        {"pp", m.pp},
        {"desc", m.descDe},
    };
}

// Werte einer Art in einer Form (form außerhalb → Grundform)
const BattleData& formData(const SpeciesInfo& s, int form)
{
    return form >= 0 && form < int(s.forms.size()) ? static_cast<const BattleData&>(s.forms[size_t(form)])
                                                   : static_cast<const BattleData&>(s);
}

bool validSpecies(const GameData& d, int id) { return id > 0 && id <= d.speciesCount(); }

} // namespace

// ── Bausteine ───────────────────────────────────────────────────────────────────────────────────────────────────

std::string formatDe(double value, int decimals)
{
    decimals = std::max(0, std::min(3, decimals));
    if (!std::isfinite(value) || std::fabs(value) >= 1e15)
    {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.*f", decimals, value);
        return buf;
    }
    // Genau runden wie QLocale („5 aufwärts“ auf dem exakten Binärwert): |value| = M · 2^e, M ganzzahlig < 2^53
    unsigned long long p = 1;
    for (int i = 0; i < decimals; i++)
        p *= 10;
    int e = 0;
    const double fr = std::frexp(std::fabs(value), &e);
    const unsigned long long m = static_cast<unsigned long long>(std::ldexp(fr, 53));
    const int shift = 53 - e;   // > 0, weil |value| < 1e15 < 2^50
    const unsigned long long pm = m * p;   // < 2^63
    unsigned long long q = 0;
    if (shift < 64)
    {
        q = pm >> shift;
        const unsigned long long rest = pm & ((1ULL << shift) - 1);
        if (rest >= (1ULL << (shift - 1)))
            q++;
    }
    std::string out = std::signbit(value) && q != 0 ? "-" : "";
    out += grouped(q / p);
    if (decimals > 0)
        out += "," + pad(static_cast<long long>(q % p), decimals);
    return out;
}

std::string formatDe(long long value)
{
    return (value < 0 ? "-" : "") + grouped(static_cast<unsigned long long>(value < 0 ? -value : value));
}

std::string playTimeText(long long seconds)
{
    return std::to_string(seconds / 3600) + ":" + pad(seconds / 60 % 60, 2);
}

// ── Live-Spielstand ─────────────────────────────────────────────────────────────────────────────────────────────

json mon(const GameData& d, const Pokemon& m, bool fromBattle)
{
    const bool known = validSpecies(d, m.species);
    const int form = d.formIndex(m.species, m.form);
    const BattleData* b = d.battleData(m.species, form);
    std::string sprite = std::to_string(m.species);
    if (known && form >= 0)
        sprite = d.species[m.species].forms[size_t(form)].sprite;

    json moves = json::array();
    for (size_t i = 0; i < m.moves.size(); i++)
    {
        const int id = m.moves[i];
        const bool ok = id > 0 && id < int(d.moves.size());
        const int base = ok ? d.moves[id].pp : 0;
        moves.push_back({
            {"name", ok ? d.moves[id].de : "#" + std::to_string(id)},
            {"type", ok ? d.moves[id].type : -1},
            {"pp", i < m.pp.size() ? m.pp[i] : 0},
            {"maxPp", base + base * (i < m.ppUps.size() ? m.ppUps[i] : 0) / 5},   // wie Hub: AP-Plus je +20 %
        });
    }

    return {
        {"key", m.key()},
        {"nick", m.egg ? std::string("EI") : m.nickname},
        {"species", m.species},
        {"name", speciesName(d, m.species)},
        {"form", form},
        {"formName", known && form >= 0 ? d.species[m.species].forms[size_t(form)].de : std::string()},
        {"sprite", m.egg ? std::string("egg") : sprite},
        {"female", known && form < 0 && m.gender == 1 && d.species[m.species].femaleSprite},
        {"egg", m.egg},
        {"level", m.level},
        {"hp", m.hp},
        {"maxHp", m.stats[0]},
        {"fainted", m.inParty && !m.egg && m.hp == 0},
        {"gender", m.gender},
        {"status", m.inParty ? statusLabel(m.status) : std::string()},
        {"shiny", m.shiny},
        {"fromBattle", fromBattle},
        {"types", b ? typeList(b->types) : json::array()},
        {"item", itemName(d, m.item)},
        {"nature", m.nature >= 0 && m.nature < int(d.natures.size()) ? d.natures[size_t(m.nature)].de : std::string()},
        {"ability", m.ability > 0 && m.ability < int(d.abilities.size()) ? d.abilities[m.ability].de : std::string()},
        {"moves", moves},
        {"exp", static_cast<long long>(m.exp)},
        {"expThis", m.expThis},
        {"expNext", m.expNext},
        {"metLocation", placeName(d, m.metLocation)},
        {"eggLocation", placeName(d, m.eggLocation)},
        {"metLevel", m.metLevel},
        {"metDate", dateText(m.metDate)},
        {"ball", itemName(d, m.ball)},
        {"ballKey", ballKey(d, m.ball)},
        {"ot", m.otName},
        {"tid", pad(m.tid, 5)},
        {"friendship", m.friendship},
    };
}

json live(const GameData& d, const std::string& state, const LiveSave* save, const SaveContents* c)
{
    json out = json::object();
    out["state"] = state;
    if (!c)
        return out;
    const TrainerInfo& t = c->trainer;
    out["trainer"] = {
        {"name", t.name},
        {"tid", pad(t.tid, 5)},
        {"badges", t.badgeCount},
        {"playTime", std::to_string(t.playTime.hours) + ":" + pad(t.playTime.minutes, 2)},
    };
    json party = json::array();
    bool inBattle = false;
    for (size_t i = 0; i < c->party.size(); i++)
    {
        const bool fromBattle = save && i < save->partyFromBattle.size() && save->partyFromBattle[i];
        inBattle = inBattle || fromBattle;
        party.push_back(mon(d, c->party[i], fromBattle));
    }
    out["party"] = std::move(party);
    out["inBattle"] = inBattle;
    json daycare = json::array();
    for (const DaycareMon& dm : c->daycare)
    {
        json m = mon(d, dm.mon, false);
        m["levelNow"] = dm.levelNow;
        daycare.push_back(std::move(m));
    }
    out["daycare"] = std::move(daycare);
    int boxed = 0;
    json names = json::array();
    for (const BoxInfo& b : c->boxes)
    {
        names.push_back(b.name);
        for (const auto& m : b.mons)
            boxed += m.has_value();
    }
    out["boxed"] = boxed;
    out["boxNames"] = std::move(names);
    out["currentBox"] = c->currentBox;
    return out;
}

json box(const GameData& d, const SaveContents* c, int box)
{
    json out = json::array();
    if (!c || box < 0 || box >= int(c->boxes.size()))
        return out;
    for (const auto& m : c->boxes[size_t(box)].mons)
        out.push_back(m ? mon(d, *m, false) : json(nullptr));
    return out;
}

// ── Run ─────────────────────────────────────────────────────────────────────────────────────────────────────────

std::array<bool, 8> badgesNow(const SaveContents* live, const RunState* run)
{
    if (live)
        return live->trainer.badges;
    return run ? run->badges : std::array<bool, 8>{};
}

std::vector<bool> fightsDoneNow(const GameData& d, const SaveContents* live, const RunState* run)
{
    if (live && live->fightsDone.size() == d.fights.size())
        return live->fightsDone;
    return fightsDoneByBadges(d, badgesNow(live, run), false);
}

json runLog(const GameData& d, const RunState* run)
{
    json out = json::array();
    if (!run)
        return out;
    for (const RunLogEntry& e : run->log)
    {
        const std::string& type = e.type;
        json m = {{"type", type}, {"time", playTimeText(e.playTime)}, {"chapter", e.badges}};
        std::vector<std::string> sub;
        // Mit Spitzname: der steht als Name, die Art kommt nach vorn in die Zeile darunter
        const bool nick = !e.nick.empty();
        const std::string name = nick ? e.nick : speciesName(d, e.species);
        if (type == "start")
        {
            m["name"] = "Run begonnen";
            sub.push_back(std::to_string(e.from) + " Pokémon übernommen");
        }
        else if (type == "badge")
        {
            m["name"] = "Orden Nr. " + std::to_string(e.badges);
            if (e.badges >= 1 && e.badges <= int(d.levelCaps.size()))
                sub.push_back(d.levelCaps[size_t(e.badges - 1)].de);   // Arenen in Platin fest in Cap-Reihenfolge
            m["badge"] = e.bit;                                          // Bild: Orden-Nr. im Spiel
        }
        else if (type == "rewind")
        {
            m["name"] = "Älterer Stand geladen";
            sub.push_back("Savestate? Spielzeit zurück auf " + playTimeText(e.playTime));
        }
        else if (type == "egg")
        {
            m["name"] = "Ei";
            m["species"] = 0;                                            // was drin ist, verrät erst das Schlüpfen
            if (e.met) sub.push_back(placeName(d, e.met));
        }
        else
        {
            m["name"] = name;
            m["species"] = e.species;
            if (nick && type != "evolve") sub.push_back(speciesName(d, e.species));
            if (type == "catch" || type == "starter" || type == "gift")
            {
                if (e.level) sub.push_back("Lv " + std::to_string(e.level));
                if (e.met) sub.push_back(placeName(d, e.met));
                if (type != "gift" && e.ball) sub.push_back(itemName(d, e.ball));
            }
            else if (type == "hatch") { if (e.met) sub.push_back(placeName(d, e.met)); }
            else if (type == "evolve") sub.push_back("aus " + speciesName(d, e.from) + " · Lv " + std::to_string(e.level));
            else if (type == "death") sub.push_back("Lv " + std::to_string(e.level) + (e.from == 1 ? " · von Hand markiert" : ""));
            else if (type == "revive") sub.push_back("Tod zurückgenommen");
            else if (type == "level") sub.push_back("Lv " + std::to_string(e.from) + " → " + std::to_string(e.level));
            else if (type == "gone") sub.push_back(e.from == 1 ? std::string("war tot – freigelassen") : "Lv " + std::to_string(e.level));
        }
        m["sub"] = join(sub, " · ");
        out.push_back(std::move(m));
    }
    return out;
}

json runSummary(const GameData& d, const RunState* run, const SaveContents* live)
{
    json out = json::object();
    json dead = json::object();
    if (run)
        for (const auto& [id, m] : run->mons)
            if (m.fate == MonFate::Dead)
                dead[id] = {{"level", m.deathLevel}, {"time", playTimeText(m.deathPlayTime)}};
    out["dead"] = dead;

    // Nächster Level-Cap: erster Cap-Kampf ab dem nächsten Story-Kampf (gleiche Logik wie die Run-Seite; die Story-Marker
    // erkennen auch Rivale an der Liga und jeden Top-Vier-Sieg). Drüber zählen nur lebende Team-Pokémon.
    const LevelCap* cap = nullptr;
    if (live && !d.levelCaps.empty())
        cap = d.fights.empty() ? &d.levelCaps[size_t(std::min(live->trainer.badgeCount, int(d.levelCaps.size()) - 1))]
                               : capFrom(d, nextFight(fightsDoneNow(d, live, run)));
    if (cap)
    {
        json over = json::array();
        for (const Pokemon& p : live->party)
            if (!p.egg && p.level > cap->cap && !dead.contains(p.key()))
                over.push_back({{"nick", p.nickname}, {"level", p.level}});
        out["cap"] = {{"level", cap->cap}, {"name", cap->de}, {"final", cap->final}, {"over", over}};
    }
    return out;
}

json runPage(const GameData& d, const RunState* run, const SaveContents* live)
{
    json out = json::object();

    // Kämpfe mit Fortschritt; der Rivale heißt wie im Spielstand (sonst Platzhalter aus den Daten)
    // Geschafft je Kampf über die Story-Marker (CLAUDE.md 8.4); nächster = erster nicht geschaffter. Später liegende
    // Kämpfe können schon geschafft sein (außer der Reihe gewonnen) – die Seite zeigt sie dann grau.
    const std::array<bool, 8> badges = badgesNow(live, run);
    const std::vector<bool> done = fightsDoneNow(d, live, run);
    const int next = nextFight(done);
    const std::string rival = live ? live->trainer.rival : std::string();
    json fights = json::array(), badgeList = json::array();
    int doneCount = 0;
    for (size_t i = 0; i < d.fights.size(); i++)
    {
        const Fight& f = d.fights[i];
        doneCount += done[i];
        fights.push_back({
            {"cls", f.cls}, {"kind", f.kind.de},
            {"name", f.rival && !rival.empty() ? rival : f.name.de},
            {"place", f.place.de}, {"ace", f.ace},
            {"cap", f.cap >= 0 ? d.levelCaps[size_t(f.cap)].cap : 0}, {"badge", f.badge},
            {"done", bool(done[i])},
        });
        if (f.badge >= 0 && f.badge < 8)
            badgeList.push_back({{"bit", f.badge}, {"earned", badges[size_t(f.badge)]}});
    }
    out["fights"] = std::move(fights);
    out["badges"] = std::move(badgeList);
    out["next"] = next;
    out["doneCount"] = doneCount;
    const LevelCap* cap = capFrom(d, next);
    out["capLevel"] = cap ? cap->cap : 0;
    out["hasRun"] = run != nullptr;

    // Bilanz und Friedhof (Tote: neueste zuerst)
    int caught = 0, dead = 0, gone = 0;
    std::vector<const RunMon*> graves, goneMons;
    if (run)
        for (const auto& [id, m] : run->mons)
        {
            caught++;
            if (m.fate == MonFate::Dead) { dead++; graves.push_back(&m); }
            else if (m.fate == MonFate::Gone) { gone++; goneMons.push_back(&m); }
        }
    std::sort(graves.begin(), graves.end(), [](const RunMon* a, const RunMon* b) {
        return a->deathPlayTime != b->deathPlayTime ? a->deathPlayTime > b->deathPlayTime : a->id < b->id;
    });
    json graveList = json::array(), goneList = json::array();
    for (const RunMon* m : graves)
    {
        const int sp = m->deathSpecies > 0 ? m->deathSpecies : m->species;
        graveList.push_back({
            {"species", sp}, {"name", m->nick.empty() ? speciesName(d, sp) : m->nick},
            {"level", m->deathLevel > 0 ? m->deathLevel : m->level},
            {"place", m->origin == MonOrigin::Starter ? std::string("Starter") : placeName(d, m->eggMet ? m->eggMet : m->met)},
            {"time", playTimeText(m->deathPlayTime)},
        });
    }
    for (const RunMon* m : goneMons)
        goneList.push_back({{"species", m->species}, {"name", m->nick.empty() ? speciesName(d, m->species) : m->nick},
                            {"level", m->level}});
    out["caught"] = caught;
    out["dead"] = dead;
    out["gone"] = gone;
    out["graves"] = std::move(graveList);
    out["goneList"] = std::move(goneList);
    return out;
}

// ── Duo ─────────────────────────────────────────────────────────────────────────────────────────────────────────

namespace {

// Ein Pokémon einer Duo-Seite, Felder wie mon() – live = Werte aus dem Broadcast des Partners (oder nullptr)
json duoMon(const GameData& d, const duo::Mon& m, const duo::LiveMon* live)
{
    const bool known = validSpecies(d, m.species);
    const int form = d.formIndex(m.species, m.form);
    const BattleData* b = d.battleData(m.species, form);
    std::string sprite = std::to_string(m.species);
    if (known && form >= 0)
        sprite = d.species[m.species].forms[size_t(form)].sprite;

    int hp = m.hp, maxHp = m.maxHp, status = m.status, level = m.level;
    if (live)
    {
        hp = live->hp;
        maxHp = live->maxHp;
        status = live->status;
        level = live->level;
    }
    const bool team = m.area == "team";
    return {
        {"key", m.key},
        {"nick", m.egg ? std::string("EI") : m.nick.empty() ? speciesName(d, m.species) : m.nick},
        {"species", m.species},
        {"name", speciesName(d, m.species)},
        {"form", form},
        {"formName", known && form >= 0 ? d.species[m.species].forms[size_t(form)].de : std::string()},
        {"sprite", m.egg ? std::string("egg") : sprite},
        {"female", known && form < 0 && m.gender == 1 && d.species[m.species].femaleSprite},
        {"egg", m.egg},
        {"level", level},
        {"hp", hp},
        {"maxHp", maxHp},
        {"fainted", team && !m.egg && maxHp > 0 && hp == 0},
        {"gender", m.gender},
        {"status", team ? statusLabel(uint32_t(status)) : std::string()},
        {"shiny", m.shiny},
        {"fromBattle", false},   // welches Pokémon gerade kämpft, steht nicht im Broadcast (nur „Kampf läuft“)
        {"types", b ? typeList(b->types) : json::array()},
        {"metLocation", placeName(d, m.met)},
        {"eggLocation", placeName(d, m.eggMet)},
        {"metLevel", m.metLevel},
        {"metDate", dateText(m.metDate)},
        {"ball", itemName(d, m.ball)},
        {"ballKey", ballKey(d, m.ball)},
        {"own", m.own},
        {"dead", m.fate == "dead"},
        {"deathLevel", m.deathLevel},
    };
}

json duoSide(const GameData& d, const duo::Side& s, int slot, const duo::LiveTeam* live)
{
    std::map<std::string, const duo::LiveMon*> liveByKey;
    if (live)
        for (const duo::LiveMon& lm : live->party)
            liveByKey[lm.key] = &lm;

    std::vector<const duo::Mon*> team;
    int boxed = 0, dead = 0, gone = 0;
    for (const duo::Mon& m : s.mons)
    {
        if (m.area == "team")
            team.push_back(&m);
        else if (m.area == "box" || m.area == "daycare")
            boxed++;
        dead += m.fate == "dead";
        gone += m.fate == "gone";
    }
    std::stable_sort(team.begin(), team.end(), [](const duo::Mon* a, const duo::Mon* b) { return a->slot < b->slot; });
    json teamJson = json::array();
    for (const duo::Mon* m : team)
    {
        const auto it = liveByKey.find(m->key);
        teamJson.push_back(duoMon(d, *m, it != liveByKey.end() ? it->second : nullptr));
    }
    int badges = 0;
    for (bool b : s.badges)
        badges += b;
    return {
        {"slot", slot},
        {"name", s.name},
        {"tid", pad(s.tid, 5)},
        {"badges", badges},
        {"champion", s.champion},
        {"playTime", playTimeText(s.playTime)},
        {"live", live != nullptr},
        {"battle", live && live->battle},
        {"team", std::move(teamJson)},
        {"boxed", boxed},
        {"dead", dead},
        {"gone", gone},
    };
}

} // namespace

json duoPage(const GameData& d, const json& status, const duo::Shared& shared, int mySlot, const duo::LiveTeam* partnerLive)
{
    json out = {{"status", status}, {"mySlot", mySlot}, {"me", nullptr}, {"partner", nullptr}};
    if (mySlot != 1 && mySlot != 2)
        return out;
    const int other = 3 - mySlot;
    if (const auto& me = shared.sides[size_t(mySlot - 1)])
        out["me"] = duoSide(d, *me, mySlot, nullptr);
    if (const auto& partner = shared.sides[size_t(other - 1)])
        out["partner"] = duoSide(d, *partner, other, partnerLive);
    return out;
}

// ── Soul-Link-Paare (7d) ────────────────────────────────────────────────────────────────────────────────────────

namespace {

// Kleine Karte eines Pokémon für Paar-Zeilen und die Partner-Auswahl
json duoChip(const GameData& d, const duo::Mon& m)
{
    const bool known = validSpecies(d, m.species);
    const int form = d.formIndex(m.species, m.form);
    std::string sprite = std::to_string(m.species);
    if (known && form >= 0)
        sprite = d.species[m.species].forms[size_t(form)].sprite;
    const bool dead = m.fate == "dead";
    std::string where = dead ? "Tot"
                      : m.area == "team" ? "Team"
                      : m.area == "box" ? (m.box >= 0 ? "Box " + std::to_string(m.box + 1) : std::string("Box"))
                      : m.area == "daycare" ? "Pension"
                      : "—";
    return {
        {"key", m.key},
        {"nick", m.egg ? std::string("EI") : m.nick.empty() ? speciesName(d, m.species) : m.nick},
        {"species", m.species},
        {"form", form},
        {"sprite", m.egg ? std::string("egg") : sprite},
        {"female", known && form < 0 && m.gender == 1 && d.species[m.species].femaleSprite},
        {"egg", m.egg},
        {"level", m.level},
        {"shiny", m.shiny},
        {"dead", dead},
        {"where", std::move(where)},
    };
}

// Starter wie Hub hub-save.js: Fangort Route 201 (16), Lv 5, kein Ei-Ort
bool duoStarter(const duo::Mon& m)
{
    return m.met == 16 && m.metLevel == 5 && !m.eggMet;
}

std::string duoPlace(const GameData& d, int loc, bool starter)
{
    if (starter)
        return "Starter";
    if (!loc)
        return "Kein Fangort";
    const std::string n = placeName(d, loc);
    return n.empty() ? "Ort " + std::to_string(loc) : n;
}

// Grund, warum ein Pokémon ohne Partner ist – aus Sicht des Spielers auf diesem Gerät
std::string duoReason(soul::Reason r, bool mine, const std::string& partnerName)
{
    switch (r)
    {
    case soul::Reason::NoMatch: return mine ? partnerName + " hat hier nichts" : std::string("Du hast hier nichts");
    case soul::Reason::Extra: return "Weiterer Fang am Ort";
    case soul::Reason::Traded: return "Getauscht";
    case soul::Reason::NoLocation: return "Kein Fangort";
    case soul::Reason::Blocked: return "Manuell getrennt";
    case soul::Reason::PartnerGone: return "Partner nicht mehr da";
    case soul::Reason::Shiny: return "Shiny – Partner frei wählen";
    }
    return {};
}

// Beide Seiten + Paarbildung, aus Sicht von mySlot (me = eigene Seite)
struct DuoView
{
    const duo::Side* me = nullptr;
    const duo::Side* partner = nullptr;
    bool meIsA = true;
    duo::Links links;
    std::string partnerName;

    const duo::Mon& monA(int i) const { return sideA().mons[size_t(links.A[size_t(i)].order)]; }
    const duo::Mon& monB(int i) const { return sideB().mons[size_t(links.B[size_t(i)].order)]; }
    const duo::Side& sideA() const { return meIsA ? *me : *partner; }
    const duo::Side& sideB() const { return meIsA ? *partner : *me; }
};

std::optional<DuoView> duoView(const duo::Shared& shared, int mySlot)
{
    if (mySlot != 1 && mySlot != 2)
        return std::nullopt;
    const auto& me = shared.sides[size_t(mySlot - 1)];
    const auto& partner = shared.sides[size_t(2 - mySlot)];
    if (!me || !partner)
        return std::nullopt;
    DuoView v;
    v.me = &*me;
    v.partner = &*partner;
    v.meIsA = mySlot == 1;
    v.links = duo::computeLinks(shared);
    v.partnerName = partner->name.empty() ? std::string("Partner") : partner->name;
    return v;
}

} // namespace

json duoLinks(const GameData& d, const duo::Shared& shared, int mySlot)
{
    const auto view = duoView(shared, mySlot);
    if (!view)
        return nullptr;
    const DuoView& v = *view;
    const duo::Links& l = v.links;

    enum Sec { Death, TeamDiff, TeamSolo, Team, Box, Grave, Solo, SecCount };
    struct Row
    {
        json j;
        int date = 0, loc = 0;
        int slotMe = 99, slotPartner = 99;   // Team: Reihenfolge nach dem eigenen Team, dann dem des Partners
    };
    std::vector<Row> rows[SecCount];
    int pairs = 0;

    for (const soul::Pair& p : l.result.pairs)
    {
        const soul::Entry& ea = l.A[size_t(p.a)];
        const soul::Entry& eb = l.B[size_t(p.b)];
        const soul::Entry& meE = v.meIsA ? ea : eb;
        const soul::Entry& paE = v.meIsA ? eb : ea;
        const duo::Mon& meM = v.meIsA ? v.monA(p.a) : v.monB(p.b);
        const duo::Mon& paM = v.meIsA ? v.monB(p.b) : v.monA(p.a);
        const bool deadMe = soul::isDead(meE), deadPa = soul::isDead(paE);
        const bool teamMe = meE.status == soul::Status::Team, teamPa = paE.status == soul::Status::Team;

        Sec sec;
        std::string state = "ok", note, markDead;
        if (deadMe && deadPa)
        {
            sec = Grave;
            state = "dead";
        }
        else if (deadMe != deadPa)
        {
            sec = Death;
            state = "death";
            if (deadPa)
            {
                note = "Bei " + v.partnerName + " ist es tot – laut Soul Link muss deins auch sterben.";
                markDead = meE.key;
            }
            else
                note = "Deins ist tot – " + v.partnerName + " muss seins noch als tot markieren.";
        }
        else if (teamMe != teamPa)
        {
            sec = TeamDiff;
            state = "team";
            note = teamMe ? "Bei " + v.partnerName + " ist es nicht im Team." : std::string("Bei dir ist es nicht im Team.");
        }
        else
            sec = teamMe ? Team : Box;

        const bool locked = l.locked.count(ea.key) > 0;
        const std::string src = locked ? "locked" : p.manual ? "manual" : p.sure ? "auto" : "check";
        const std::string srcText = locked ? "fest" : p.manual ? "manuell" : p.sure ? "auto" : "prüfen";
        Row r;
        r.date = std::min(soul::dateNum(ea), soul::dateNum(eb));
        r.loc = p.loc;
        r.slotMe = meM.area == "team" ? meM.slot : 99;
        r.slotPartner = paM.area == "team" ? paM.slot : 99;
        r.j = {
            {"id", soul::pairId(ea.key, eb.key)},
            {"type", "pair"},
            {"state", state},
            {"loc", duoPlace(d, p.loc, duoStarter(meM) && duoStarter(paM))},
            {"src", src},
            {"srcText", srcText},
            {"me", duoChip(d, meM)},
            {"partner", duoChip(d, paM)},
            {"note", note},
            {"markDead", markDead},
        };
        rows[sec].push_back(std::move(r));
        pairs++;
    }

    auto solos = [&](const std::vector<soul::Unpaired>& list, bool sideA) {
        const bool mine = sideA == v.meIsA;
        for (const soul::Unpaired& u : list)
        {
            const soul::Entry& e = (sideA ? l.A : l.B)[size_t(u.e)];
            const duo::Mon& m = sideA ? v.monA(u.e) : v.monB(u.e);
            const bool todo = e.status == soul::Status::Team && !m.egg;
            Row r;
            r.date = soul::dateNum(e);
            r.loc = soul::encounterLocation(e);
            r.j = {
                {"id", e.key},
                {"type", "solo"},
                {"state", todo ? "team" : "solo"},
                {"loc", duoPlace(d, r.loc, duoStarter(m))},
                {"src", ""},
                {"srcText", ""},
                {"me", mine ? duoChip(d, m) : json(nullptr)},
                {"partner", mine ? json(nullptr) : duoChip(d, m)},
                {"note", duoReason(u.reason, mine, v.partnerName)},
                {"markDead", ""},
            };
            rows[todo ? TeamSolo : Solo].push_back(std::move(r));
        }
    };
    solos(l.result.unpairedA, true);
    solos(l.result.unpairedB, false);

    // Reihenfolge wie Hub: nach Datum, dann Ort; das Team nach dem eigenen Team (der Partner-Platz entscheidet danach)
    for (int s = 0; s < SecCount; s++)
        std::stable_sort(rows[s].begin(), rows[s].end(), [&](const Row& x, const Row& y) {
            if (s == Team && (x.slotMe != y.slotMe || x.slotPartner != y.slotPartner))
                return x.slotMe != y.slotMe ? x.slotMe < y.slotMe : x.slotPartner < y.slotPartner;
            return x.date != y.date ? x.date < y.date : x.loc < y.loc;
        });

    static const struct { const char* key; const char* title; const char* hint; bool todo; } SECTIONS[SecCount] = {
        {"death", "Partner tot", "Im Soul Link stirbt der Partner mit.", true},
        {"teamDiff", "Nur einer im Team", "Beide ins Team oder beide in die Box.", true},
        {"teamSolo", "Im Team ohne Partner", "Partner wählen – oder „Nicht im Run“, wenn es nicht zum Run gehört (z. B. VM-Helfer).", true},
        {"team", "Team", "", false},
        {"box", "Box", "", false},
        {"grave", "Friedhof", "", false},
        {"solo", "Ohne Partner", "Partner wählen, falls einer fehlt.", false},
    };
    json sections = json::array();
    int todo = 0;
    for (int s = 0; s < SecCount; s++)
    {
        if (rows[s].empty())
            continue;
        if (SECTIONS[s].todo)
            todo += int(rows[s].size());
        json list = json::array();
        for (Row& r : rows[s])
            list.push_back(std::move(r.j));
        sections.push_back({{"key", SECTIONS[s].key}, {"title", SECTIONS[s].title}, {"hint", SECTIONS[s].hint},
                            {"todo", SECTIONS[s].todo}, {"rows", std::move(list)}});
    }

    json ignored = json::array();
    for (bool sideA : {v.meIsA, !v.meIsA})   // eigene zuerst
        for (int i : sideA ? l.result.ignoredA : l.result.ignoredB)
        {
            json c = duoChip(d, sideA ? v.monA(i) : v.monB(i));
            c["mine"] = sideA == v.meIsA;
            ignored.push_back(std::move(c));
        }
    return {{"todo", todo}, {"pairs", pairs}, {"sections", std::move(sections)}, {"ignored", std::move(ignored)}};
}

json duoPick(const GameData& d, const duo::Shared& shared, int mySlot, const std::string& key)
{
    const auto view = duoView(shared, mySlot);
    if (!view)
        return json::object();
    const DuoView& v = *view;
    const duo::Links& l = v.links;
    int ia = -1, ib = -1;
    for (size_t i = 0; i < l.A.size() && ia < 0; i++)
        if (l.A[i].key == key) ia = int(i);
    for (size_t i = 0; ia < 0 && i < l.B.size() && ib < 0; i++)
        if (l.B[i].key == key) ib = int(i);
    if ((ia < 0 && ib < 0) || l.locked.count(key))
        return json::object();
    const bool selfA = ia >= 0;
    const soul::Entry& self = selfA ? l.A[size_t(ia)] : l.B[size_t(ib)];
    const duo::Mon& selfM = selfA ? v.monA(ia) : v.monB(ib);
    const std::vector<soul::Entry>& other = selfA ? l.B : l.A;
    const int loc = soul::encounterLocation(self);

    // Partner je Schlüssel (für „schon verknüpft“) und Ignorierte der anderen Seite
    std::map<std::string, int> pairedWith;   // Schlüssel auf der anderen Seite → Index des Partners auf unserer Seite
    for (const soul::Pair& p : l.result.pairs)
        pairedWith[selfA ? l.B[size_t(p.b)].key : l.A[size_t(p.a)].key] = selfA ? p.a : p.b;
    std::set<int> ignored;
    for (int i : selfA ? l.result.ignoredB : l.result.ignoredA)
        ignored.insert(i);
    const std::string current = soul::partnerOf(l.result, l.A, l.B, key);

    json same = json::array(), free = json::array(), taken = json::array(), cur = nullptr;
    for (size_t i = 0; i < other.size(); i++)
    {
        const soul::Entry& e = other[i];
        const duo::Mon& m = selfA ? v.monB(int(i)) : v.monA(int(i));
        if (e.key == current)
        {
            cur = duoChip(d, m);
            continue;
        }
        if (ignored.count(int(i)) || l.locked.count(e.key))
            continue;
        json c = duoChip(d, m);
        c["lock"] = !self.autoLink || !e.autoLink;
        std::string sub = duoPlace(d, soul::encounterLocation(e), duoStarter(m));
        const auto pw = pairedWith.find(e.key);
        if (pw != pairedWith.end())
        {
            const duo::Mon& partnerOfIt = selfA ? v.monA(pw->second) : v.monB(pw->second);
            sub += " · ⇄ " + duoChip(d, partnerOfIt)["nick"].get<std::string>();
        }
        c["sub"] = sub;
        if (soul::encounterLocation(e) == loc)
            same.push_back(std::move(c));
        else if (pw != pairedWith.end())
            taken.push_back(std::move(c));
        else
            free.push_back(std::move(c));
    }
    json groups = json::array();
    if (!same.empty()) groups.push_back({{"title", "Gleicher Fangort"}, {"items", std::move(same)}});
    if (!free.empty()) groups.push_back({{"title", "Ohne Partner"}, {"items", std::move(free)}});
    if (!taken.empty()) groups.push_back({{"title", "Schon verknüpft – wird dabei getrennt"}, {"items", std::move(taken)}});

    json selfChip = duoChip(d, selfM);
    selfChip["mine"] = selfA == v.meIsA;
    return {{"self", std::move(selfChip)}, {"loc", duoPlace(d, loc, duoStarter(selfM))}, {"current", std::move(cur)},
            {"groups", std::move(groups)}};
}

// ── Typen und Pokédex ───────────────────────────────────────────────────────────────────────────────────────────

json types(const GameData& d)
{
    json out = json::array();
    for (int i = 0; i < realTypeCount(d); i++)
    {
        const TypeInfo& t = d.types[size_t(i)];
        out.push_back({{"id", i}, {"key", t.key}, {"de", t.de}, {"en", t.en}});
    }
    return out;
}

json defenseProfile(const GameData& d, int def1, int def2)
{
    return groups(nuzlocke::defenseProfile(d, def1, def2));
}

json offenseProfile(const GameData& d, int atk)
{
    return groups(nuzlocke::offenseProfile(d, atk));
}

json speciesWithTypes(const GameData& d, int t1, int t2)
{
    json out = json::array();
    for (int id : nuzlocke::speciesWithTypes(d, t1, t2))
        out.push_back({{"id", id}, {"name", d.species[size_t(id)].de}});
    return out;
}

json searchSpecies(const GameData& d, const std::string& query)
{
    json out = json::array();
    for (int id : nuzlocke::searchSpecies(d, query))
    {
        const SpeciesInfo& s = d.species[size_t(id)];
        out.push_back({{"id", id}, {"name", s.de}, {"types", typeList(s.types)}});
    }
    return out;
}

json speciesDetail(const GameData& d, int id, int form)
{
    if (!validSpecies(d, id))
        return json::object();
    const SpeciesInfo& s = d.species[size_t(id)];
    const bool hasForm = form >= 0 && form < int(s.forms.size());
    const BattleData& b = formData(s, form);

    json out = json::object();
    out["id"] = id;
    out["name"] = s.de;
    out["nameEn"] = s.en;
    out["category"] = s.categoryDe.empty() ? std::string() : s.categoryDe + "-Pokémon";
    out["sprite"] = hasForm ? s.forms[size_t(form)].sprite : std::to_string(id);
    out["types"] = typeList(b.types);
    out["form"] = form;
    // Hinweis zur gewählten Form, wenn sie keine eigenen Werte hat
    std::string note;
    if (hasForm && s.forms[size_t(form)].battleOnly)
        note = "Diese Form gibt es nur im Kampf. Werte wie die Grundform.";
    else if (hasForm && s.forms[size_t(form)].look)
        note = s.forms[size_t(form)].types != s.types ? "Anderer Typ, sonst Werte wie die Grundform."
                                                      : "Nur das Aussehen ist anders – Werte wie die Grundform.";
    out["formNote"] = note;
    out["hasFemale"] = s.femaleSprite && !hasForm;   // ♂/♀-Umschalter (nur Grundform)

    // Formen (nur wenn es welche mit eigenen Werten gibt). Daten stehen in Spiel-Reihenfolge (Arceus: „???“ = Form 9);
    // zur Anzeige kommt „???“ ans Ende – kein richtiger Typ. Ausgewählt wird über "index", nicht über die Position.
    json forms = json::array();
    if (!s.forms.empty())
    {
        forms.push_back({{"index", -1}, {"name", s.formDe.empty() ? std::string("Normal") : s.formDe}});
        json last = json::array();
        for (int i = 0; i < int(s.forms.size()); i++)
            (s.forms[size_t(i)].key == "unknown" ? last : forms).push_back({{"index", i}, {"name", s.forms[size_t(i)].de}});
        for (json& f : last)
            forms.push_back(std::move(f));
    }
    out["forms"] = std::move(forms);

    // Basiswerte
    static const char* STAT_NAMES[6] = {"KP", "Angriff", "Verteidigung", "Sp. Angriff", "Sp. Vert.", "Initiative"};
    json stats = json::array();
    int total = 0;
    for (int i = 0; i < 6; i++)
    {
        stats.push_back({{"label", STAT_NAMES[i]}, {"value", b.stats[size_t(i)]}});
        total += b.stats[size_t(i)];
    }
    out["stats"] = std::move(stats);
    out["total"] = total;

    // Fähigkeiten
    json abilities = json::array();
    for (int a : b.abilities)
        if (a > 0 && a < int(d.abilities.size()))
            abilities.push_back({{"name", d.abilities[size_t(a)].de}, {"desc", d.abilities[size_t(a)].descDe}});
    out["abilities"] = std::move(abilities);

    // Steckbrief
    out["catchRate"] = b.catchRate;
    out["gender"] = genderText(b.gender);
    out["height"] = decimal1(b.heightDm, "m");
    out["weight"] = decimal1(b.weightHg, "kg");
    out["baseExp"] = b.baseExp;
    out["friendship"] = b.friendship;
    out["growth"] = b.growth >= 0 && b.growth < int(d.growthRates.size()) ? d.growthRates[size_t(b.growth)].de : std::string();
    std::vector<std::string> eggGroups;
    for (int g : b.eggGroups)
        if (g > 0 && g < int(d.eggGroups.size()))
            eggGroups.push_back(d.eggGroups[size_t(g)].de);
    out["eggGroups"] = join(eggGroups, ", ");
    out["hatch"] = b.hatchCycles > 0
        ? std::to_string(b.hatchCycles) + " Zyklen (≈ " + formatDe(b.hatchCycles * 255LL) + " Schritte)" : std::string();
    std::vector<std::string> evs;
    for (int i = 0; i < 6; i++)
        if (b.evYield[size_t(i)] > 0)
            evs.push_back(std::to_string(b.evYield[size_t(i)]) + " " + STAT_NAMES[i]);
    out["evYield"] = join(evs, ", ");
    std::vector<std::string> held;
    for (int it : b.heldItems)
        if (it > 0 && it < int(d.items.size()))
            held.push_back(d.items[size_t(it)].de);
    out["heldItems"] = join(held, ", ");

    // Typ-Wirkung auf dieses Pokémon
    out["defense"] = views::defenseProfile(d, b.types.empty() ? -1 : b.types[0], b.types.size() > 1 ? b.types[1] : -1);

    // Entwicklung: Wege mit Bedingungen
    json paths = json::array();
    for (const auto& path : evolutionPaths(d, id))
    {
        json steps = json::array();
        for (const auto& step : path)
        {
            std::string cond;
            if (step.evolution >= 0)
                cond = describeEvolution(d, d.species[size_t(step.from)].evolutions[size_t(step.evolution)]);
            steps.push_back({{"id", step.species}, {"name", d.species[size_t(step.species)].de}, {"cond", cond}});
        }
        paths.push_back(std::move(steps));
    }
    out["evolutions"] = std::move(paths);

    // Attacken
    json level = json::array(), tm = json::array(), tutor = json::array(), egg = json::array();
    for (const auto& [lv, move] : b.learnset.level)
    {
        json m = moveEntry(d, move);
        m["tag"] = lv <= 1 ? std::string("Start") : std::to_string(lv);
        level.push_back(std::move(m));
    }
    for (int machine : b.learnset.tm)
    {
        if (machine < 0 || machine >= int(d.machines.size()))
            continue;
        json m = moveEntry(d, d.machines[size_t(machine)].move);
        std::string name = d.machines[size_t(machine)].name;
        for (size_t p = name.find("HM"); p != std::string::npos; p = name.find("HM", p + 2))
            name.replace(p, 2, "VM");
        m["tag"] = name;
        tm.push_back(std::move(m));
    }
    for (int move : b.learnset.tutor)
    {
        json m = moveEntry(d, move);
        m["tag"] = "Tutor";
        tutor.push_back(std::move(m));
    }
    for (int move : eggMoves(d, id))
    {
        json m = moveEntry(d, move);
        m["tag"] = "Ei";
        egg.push_back(std::move(m));
    }
    out["moves"] = {{"level", level}, {"tm", tm}, {"tutor", tutor}, {"egg", egg}};

    // Fundorte
    json places = json::array();
    for (const auto& p : encounterPlaces(d, id))
    {
        json rows = json::array();
        for (const auto& r : p.rows)
            rows.push_back({{"label", r.label}, {"detail", r.detail}, {"levels", r.levels}});
        places.push_back({{"location", p.location}, {"area", p.area}, {"rows", rows}});
    }
    out["encounters"] = std::move(places);
    return out;
}

// ── Fangrate ────────────────────────────────────────────────────────────────────────────────────────────────────

json catchChances(const GameData& d, const json& input)
{
    CatchInput in;
    in.species = getInt(input, "species");
    in.form = getInt(input, "form", -1);
    in.level = getInt(input, "level", 20);
    in.hpPercent = getDouble(input, "hp", 100);
    in.falseSwipe = getBool(input, "falseSwipe");
    const std::string st = getString(input, "status");
    in.status = st == "sleep" ? CatchStatus::SleepFreeze : st == "other" ? CatchStatus::Other : CatchStatus::None;
    in.firstTurn = getBool(input, "firstTurn");
    in.darkOrCave = getBool(input, "dark");
    in.diving = getBool(input, "diving");
    in.caughtBefore = getBool(input, "caught");
    in.turn = getInt(input, "turn", 1);
    if (!validSpecies(d, in.species))
        return json::object();

    const BattleData& b = formData(d.species[size_t(in.species)], in.form);
    json balls = json::array();
    for (const BallChance& c : nuzlocke::catchChances(d, in))
        balls.push_back({
            {"key", c.key}, {"name", c.name}, {"probability", c.probability},
            {"throws", c.throwsFor90}, {"note", c.note}, {"multiplier", c.multiplier},
        });
    return {
        {"catchRate", b.catchRate},
        {"maxHp", estimateMaxHp(b.stats[0], std::max(1, in.level))},
        {"balls", balls},
    };
}

// ── Schadensrechner ─────────────────────────────────────────────────────────────────────────────────────────────

json natureOptions(const GameData& d)
{
    json out = json::array();
    // Steigt Nr./5, sinkt Nr.%5 in der Reihenfolge Ang, Vert, Init, SpAng, SpVert
    static const char* SHORT[5] = {"Ang.", "Vert.", "Init.", "Sp.Ang.", "Sp.Vert."};
    for (int i = 0; i < int(d.natures.size()); i++)
    {
        std::string text = d.natures[size_t(i)].de;
        if (i / 5 != i % 5)
            text += std::string(" (+") + SHORT[i / 5] + " −" + SHORT[i % 5] + ")";
        out.push_back({{"value", i}, {"text", text}});
    }
    return out;
}

json abilityOptions(const GameData& d, int species, int form)
{
    json out = json::array();
    if (!validSpecies(d, species))
        return out;
    for (int a : formData(d.species[size_t(species)], form).abilities)
        if (a > 0 && a < int(d.abilities.size()))
        {
            const AbilityInfo& ab = d.abilities[size_t(a)];
            const bool fx = abilityHasEffect(ab.key);
            out.push_back({{"value", ab.key}, {"text", ab.de + (fx ? "" : " (ohne Wirkung)")},
                           {"pinch", abilityPinchType(ab.key)}});
        }
    return out;
}

json itemOptions(int species, bool attacker)
{
    json out = json::array();
    out.push_back({{"value", ""}, {"text", "Kein Item"}});
    for (const DamageItem& it : damageItems())
    {
        if (attacker ? !it.attacker : !it.defender)
            continue;
        if (!it.onlySpecies.empty() && std::find(it.onlySpecies.begin(), it.onlySpecies.end(), species) == it.onlySpecies.end())
            continue;
        out.push_back({{"value", it.key}, {"text", it.nameDe}});
    }
    return out;
}

json damageMove(const GameData& d, int id)
{
    if (id <= 0 || id >= int(d.moves.size()) || d.moves[size_t(id)].category == MoveCategory::Status)
        return json::object();
    const MoveInfo& m = d.moves[size_t(id)];
    return {
        {"id", id}, {"name", m.de}, {"type", m.type},
        {"cat", m.category == MoveCategory::Physical ? "phys" : "spec"},
        {"power", m.power}, {"varPower", m.varPower},
    };
}

json moveOptions(const GameData& d, int species, int form, const std::string& query)
{
    // Was kann das Pokémon lernen? (Level, TM/VM, Tutor, Ei)
    std::vector<int> learn;
    if (validSpecies(d, species))
    {
        const BattleData& b = formData(d.species[size_t(species)], form);
        for (const auto& [lv, m] : b.learnset.level) learn.push_back(m);
        for (int t : b.learnset.tm) if (t >= 0 && t < int(d.machines.size())) learn.push_back(d.machines[size_t(t)].move);
        for (int m : b.learnset.tutor) learn.push_back(m);
        for (int m : eggMoves(d, species)) learn.push_back(m);
    }
    auto learns = [&](int id) { return std::find(learn.begin(), learn.end(), id) != learn.end(); };

    // Suchtext ohne Leerraum am Rand, Groß/Klein egal
    size_t a = 0, b = query.size();
    while (a < b && std::isspace(static_cast<unsigned char>(query[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(query[b - 1]))) b--;
    const std::string q = foldText(query.substr(a, b - a));

    struct Hit { int id; bool learn; int power; };
    std::vector<Hit> hits;
    for (int id = 1; id < int(d.moves.size()); id++)
    {
        const MoveInfo& m = d.moves[size_t(id)];
        if (m.category == MoveCategory::Status)
            continue;
        const bool hit = q.empty() ? learns(id)
                                   : foldText(m.de).find(q) != std::string::npos || foldText(m.en).find(q) != std::string::npos;
        if (hit)
            hits.push_back({id, learns(id), m.power});
    }
    // Lernbare zuerst, dann nach Stärke
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& x, const Hit& y) {
        if (x.learn != y.learn) return x.learn;
        return x.power > y.power;
    });
    json out = json::array();
    for (const Hit& h : hits)
    {
        json e = damageMove(d, h.id);
        e["learn"] = h.learn;
        out.push_back(std::move(e));
    }
    return out;
}

json damage(const GameData& d, const json& input)
{
    auto side = [](const json& m) {
        DamageSide s;
        s.species = getInt(m, "species");
        s.form = getInt(m, "form", -1);
        s.level = std::max(1, std::min(100, getInt(m, "level", 50)));
        s.nature = std::max(0, std::min(24, getInt(m, "nature", 0)));
        const json* iv = field(m, "iv");
        const json* ev = field(m, "ev");
        for (size_t i = 0; i < 6; i++)
        {
            if (iv && iv->is_array() && i < iv->size()) s.iv[i] = std::max(0, std::min(31, int(toInt((*iv)[i]))));
            if (ev && ev->is_array() && i < ev->size()) s.ev[i] = std::max(0, std::min(252, int(toInt((*ev)[i]))));
        }
        s.stageAtk = getInt(m, "stageAtk");
        s.stageSpA = getInt(m, "stageSpA");
        s.stageDef = getInt(m, "stageDef");
        s.stageSpD = getInt(m, "stageSpD");
        s.stageSpe = getInt(m, "stageSpe");
        s.ability = getString(m, "ability");
        s.item = getString(m, "item");
        s.paralyzed = getBool(m, "par");
        return s;
    };
    DamageInput in;
    in.atk = side(getObject(input, "atk"));
    in.def = side(getObject(input, "def"));
    in.move = getInt(input, "move");
    in.powerOverride = getInt(input, "power");
    in.burn = getBool(input, "burn");
    in.screens = getBool(input, "screens");
    const std::string w = getString(input, "weather");
    in.weather = w == "sun" ? Weather::Sun : w == "rain" ? Weather::Rain : Weather::None;
    in.pinch = getBool(input, "pinch");
    in.defHpPercent = std::max(1, std::min(100, getInt(input, "hp", 100)));

    const DamageResult r = calculateDamage(d, in);
    if (!r.ok)
        return {{"ok", false}, {"message", r.message}};

    auto pct = [&](int dmg) { return formatDe(dmg * 100.0 / std::max(1, r.hp), 1); };
    auto ko = [&](const KoInfo& k, const std::vector<int>& later, const std::vector<int>& first) -> json {
        if (std::max(later.back(), first.back()) <= 0)
            return {{"title", "Keine Wirkung"}, {"sub", ""}, {"hits", 0}};
        if (!k.hits)
            return {{"title", "Kein KO in 8 Treffern"}, {"sub", ""}, {"hits", 0}};
        const std::string sub = k.chance >= 1 ? std::string("garantiert")
            : formatDe(k.chance * 100, 1) + " % Chance"
              + (k.sureHits && k.sureHits <= 8 ? " · sicher nach " + std::to_string(k.sureHits) + " Treffern" : std::string());
        return {{"title", std::to_string(k.hits) + "-Treffer-KO"}, {"sub", sub}, {"hits", k.hits}};
    };
    json rolls = json::array();
    for (int v : r.rolls)
        rolls.push_back(v);

    const std::string& atkName = d.species[size_t(in.atk.species)].de;
    const std::string& defName = d.species[size_t(in.def.species)].de;
    std::string speed;
    if (r.priority > 0)
        speed = atkName + " zieht zuerst (Priorität)";
    else if (r.speedAtk == r.speedDef)
        speed = "Gleich schnell – der Zufall entscheidet";
    else
        speed = (r.speedAtk > r.speedDef ? atkName : defName) + " zieht zuerst";

    std::string immune;
    for (const AbilityInfo& ab : d.abilities)
        if (!r.immuneBy.empty() && ab.key == r.immuneBy)
            immune = ab.de;

    const double hp = std::max(1, r.hp);
    return {
        {"ok", true},
        {"min", r.rolls.front()}, {"max", r.rolls.back()},
        {"minPct", pct(r.rolls.front())}, {"maxPct", pct(r.rolls.back())},
        {"critMin", r.crits.front()}, {"critMax", r.crits.back()},
        {"critMinPct", pct(r.crits.front())}, {"critMaxPct", pct(r.crits.back())},
        {"hp", r.hp}, {"hpCur", r.hpCur},
        {"leftMin", std::max(0, r.hpCur - r.rolls.back())}, {"leftMax", std::max(0, r.hpCur - r.rolls.front())},
        {"barMin", r.rolls.front() / hp}, {"barMax", r.rolls.back() / hp},
        {"barCur", r.hpCur / hp},
        {"ko", ko(r.ko, r.later, r.rolls)}, {"koCrit", ko(r.koCrit, r.laterCrits, r.crits)},
        {"eff", r.eff},
        {"effText", r.eff == 0 ? "Keine Wirkung" : r.eff < 1 ? "Nicht sehr effektiv" : r.eff == 1 ? "Neutral" : "Sehr effektiv"},
        {"stab", r.stab}, {"fixed", r.fixed},
        {"immuneBy", immune},
        {"firstOnly", r.firstOnly.empty() ? std::string() : r.firstOnly.front() + " wirkt nur beim ersten Treffer"},
        {"speed", speed},
        {"speedValues", "Initiative " + std::to_string(r.speedAtk) + " gegen " + std::to_string(r.speedDef)},
        {"rolls", rolls},
        {"physical", r.physical},
    };
}

// ── Verteiler ───────────────────────────────────────────────────────────────────────────────────────────────────

json call(const GameData& d, const std::string& name, const json& args)
{
    if (name == "types") return views::types(d);
    if (name == "effectiveness")
        return typeEffectiveness(d, getInt(args, "atk"), getInt(args, "def1"), getInt(args, "def2", -1));
    if (name == "defenseProfile") return views::defenseProfile(d, getInt(args, "def1"), getInt(args, "def2", -1));
    if (name == "offenseProfile") return views::offenseProfile(d, getInt(args, "atk"));
    if (name == "speciesWithTypes") return views::speciesWithTypes(d, getInt(args, "t1"), getInt(args, "t2", -1));
    if (name == "searchSpecies") return views::searchSpecies(d, getString(args, "query"));
    if (name == "speciesDetail") return views::speciesDetail(d, getInt(args, "id"), getInt(args, "form", -1));
    if (name == "catchChances") return views::catchChances(d, args);
    if (name == "natureOptions") return views::natureOptions(d);
    if (name == "abilityOptions") return views::abilityOptions(d, getInt(args, "species"), getInt(args, "form", -1));
    if (name == "itemOptions") return views::itemOptions(getInt(args, "species"), getBool(args, "attacker"));
    if (name == "moveOptions")
        return views::moveOptions(d, getInt(args, "species"), getInt(args, "form", -1), getString(args, "query"));
    if (name == "damageMove") return views::damageMove(d, getInt(args, "id"));
    if (name == "damage") return views::damage(d, args);
    return {{"error", "unbekannte Ansicht: " + name}};
}

} // namespace views
} // namespace nuzlocke
