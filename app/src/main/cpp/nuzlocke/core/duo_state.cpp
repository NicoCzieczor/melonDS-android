// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/duo_state.h"

#include <algorithm>
#include <cstdlib>

#include "nuzlocke/core/run_state.h"
#include "nuzlocke/core/save_block.h"
#include "nuzlocke/core/tracker.h"

namespace nuzlocke::duo {

using json = nlohmann::json;

namespace {

const char* areaName(MonArea a)
{
    switch (a)
    {
    case MonArea::Party: return "team";
    case MonArea::Box: return "box";
    case MonArea::Daycare: return "daycare";
    }
    return "box";
}

// Schlüssel „pid-tid-sid[#n]“ → gehört er diesem Trainer? (für Pokémon, die nur noch der Run kennt)
bool ownKey(const std::string& key, int tid, int sid)
{
    const size_t a = key.find('-');
    const size_t b = a == std::string::npos ? a : key.find('-', a + 1);
    if (b == std::string::npos)
        return true;
    return std::atoi(key.c_str() + a + 1) == tid && std::atoi(key.c_str() + b + 1) == sid;
}

json dateJson(const Pk4Date& d)
{
    return json::array({d.year, d.month, d.day});
}

// ── Lesen von außen: nur gültige Werte übernehmen ──

int num(const json& j, const char* key, int lo, int hi, int def)
{
    const auto it = j.find(key);
    if (it == j.end() || !it->is_number_integer())
        return def;
    const long long v = it->get<long long>();
    return v < lo || v > hi ? def : int(v);
}

bool flag(const json& j, const char* key)
{
    const auto it = j.find(key);
    return it != j.end() && it->is_boolean() && it->get<bool>();
}

// Text ohne Steuerzeichen und höchstens maxBytes lang – sonst leer (abschneiden könnte UTF-8 zerreißen)
std::string text(const json& j, const char* key, size_t maxBytes)
{
    const auto it = j.find(key);
    if (it == j.end() || !it->is_string())
        return {};
    const std::string& s = it->get_ref<const std::string&>();
    if (s.size() > maxBytes)
        return {};
    for (unsigned char c : s)
        if (c < 0x20 || c == 0x7F)
            return {};
    return s;
}

Pk4Date date(const json& j, const char* key)
{
    const auto it = j.find(key);
    if (it == j.end() || !it->is_array() || it->size() != 3)
        return {};
    for (const json& v : *it)
        if (!v.is_number_integer())
            return {};
    const int y = (*it)[0].get<int>(), m = (*it)[1].get<int>(), d = (*it)[2].get<int>();
    if (y < 2000 || y > 2255 || m < 0 || m > 255 || d < 0 || d > 255)   // Jahr/Monat/Tag sind im Spiel je ein Byte
        return {};
    return {y, m, d};
}

std::string oneOf(const std::string& v, std::initializer_list<const char*> allowed, const char* def)
{
    for (const char* a : allowed)
        if (v == a)
            return v;
    return def;
}

std::optional<Mon> monFromJson(const json& j)
{
    if (!j.is_object())
        return std::nullopt;
    Mon m;
    m.key = text(j, "key", 40);
    m.species = num(j, "sp", 1, 493, 0);
    if (!validKey(m.key) || !m.species)
        return std::nullopt;
    m.form = num(j, "form", 0, 31, 0);
    m.nick = text(j, "nick", 40);
    m.level = num(j, "lv", 0, 100, 0);
    m.gender = num(j, "gender", 0, 2, 2);
    m.shiny = flag(j, "shiny");
    m.egg = flag(j, "egg");
    m.own = !flag(j, "traded");
    m.area = oneOf(text(j, "area", 10), {"team", "box", "daycare", "none"}, "none");
    m.box = num(j, "box", -1, 17, -1);
    m.slot = num(j, "slot", 0, 29, 0);
    m.met = num(j, "met", 0, 65535, 0);
    m.metLevel = num(j, "metLv", 0, 127, 0);
    m.eggMet = num(j, "eggMet", 0, 65535, 0);
    m.ball = num(j, "ball", 0, 65535, 0);
    m.metDate = date(j, "metDate");
    m.eggDate = date(j, "eggDate");
    m.fate = oneOf(text(j, "fate", 10), {"alive", "dead", "gone"}, "alive");
    m.deathLevel = num(j, "deathLv", 0, 100, 0);
    m.maxHp = num(j, "maxHp", 0, 999, 0);
    m.hp = num(j, "hp", 0, 999, 0);
    if (m.hp > m.maxHp)
        m.hp = m.maxHp;
    m.status = num(j, "status", 0, 255, 0);
    return m;
}

} // namespace

bool validKey(const std::string& key)
{
    // <hex 1–8>-<dezimal 1–5>-<dezimal 1–5>[#<dezimal 1–3>]
    size_t i = 0;
    auto run = [&](bool hex, size_t maxLen) {
        const size_t start = i;
        while (i < key.size() && i - start < maxLen
               && ((key[i] >= '0' && key[i] <= '9') || (hex && key[i] >= 'a' && key[i] <= 'f')))
            i++;
        return i > start;
    };
    if (!run(true, 8) || i >= key.size() || key[i++] != '-') return false;
    if (!run(false, 5) || i >= key.size() || key[i++] != '-') return false;
    if (!run(false, 5)) return false;
    if (i == key.size()) return true;
    if (key[i++] != '#' || !run(false, 3)) return false;
    return i == key.size();
}

Side buildSide(const SaveContents& live, const RunState* run)
{
    Side s;
    const TrainerInfo& t = live.trainer;
    s.name = t.name;
    s.tid = t.tid;
    s.sid = t.sid;
    s.playTime = t.playTime.totalSeconds();
    s.badges = t.badges;
    s.champion = t.gameClear;
    if (run && (run->tid != t.tid || run->sid != t.sid || run->name != t.name))
        run = nullptr;

    // Dieselbe Reihenfolge wie makeSnapshot (Team, Boxen, Pension) → dieselben Kennungen wie im Run (Doppelgänger)
    std::vector<const Pokemon*> mons;
    for (const Pokemon& m : live.party)
        mons.push_back(&m);
    for (const BoxInfo& b : live.boxes)
        for (const auto& m : b.mons)
            if (m)
                mons.push_back(&*m);
    for (const DaycareMon& d : live.daycare)
        mons.push_back(&d.mon);
    const RunSnapshot snap = makeSnapshot(live);

    std::set<std::string> seen;
    for (size_t i = 0; i < snap.mons.size() && i < mons.size(); i++)
    {
        const MonSnap& ms = snap.mons[i];
        const Pokemon& p = *mons[i];
        Mon m;
        m.key = ms.id;
        m.species = p.species;
        m.form = p.form;
        m.nick = ms.nick;
        m.level = ms.level;
        m.gender = p.gender;
        m.shiny = p.shiny;
        m.egg = p.egg;
        m.own = ms.own;
        m.area = areaName(ms.area);
        m.box = ms.box;
        m.slot = ms.slot;
        m.met = p.metLocation;
        m.metLevel = p.metLevel;
        m.eggMet = p.eggLocation;
        m.ball = p.ball;
        m.metDate = p.metDate;
        m.eggDate = p.eggDate;
        m.hp = ms.hp;
        m.maxHp = ms.maxHp;
        m.status = p.inParty ? int(p.status & 0xFF) : 0;
        if (run)
        {
            const auto it = run->mons.find(ms.id);
            if (it != run->mons.end())
            {
                m.fate = fateName(it->second.fate);
                m.deathLevel = it->second.deathLevel;
            }
        }
        seen.insert(m.key);
        s.mons.push_back(std::move(m));
    }

    // Nur noch aus dem Run bekannt: tot und freigelassen, verschwunden – oder gerade am PC-Cursor (fehlt kurz)
    if (run)
    {
        std::vector<const RunMon*> rest;
        for (const auto& kv : run->mons)
            if (!seen.count(kv.first))
                rest.push_back(&kv.second);
        std::stable_sort(rest.begin(), rest.end(), [](const RunMon* a, const RunMon* b) {
            return a->firstSeenPlayTime < b->firstSeenPlayTime;
        });
        for (const RunMon* r : rest)
        {
            Mon m;
            m.key = r->id;
            m.species = r->species;
            m.nick = r->nick;
            m.level = r->fate == MonFate::Dead && r->deathLevel ? r->deathLevel : r->level;
            m.gender = 2;
            m.own = ownKey(r->id, t.tid, t.sid);
            m.area = "none";
            m.met = r->met;
            m.metLevel = r->metLevel;
            m.eggMet = r->eggMet;
            m.ball = r->ball;
            m.metDate = r->metDate;
            m.fate = fateName(r->fate);
            m.deathLevel = r->deathLevel;
            s.mons.push_back(std::move(m));
        }
    }
    return s;
}

json sideToJson(const Side& s)
{
    int badges = 0;
    for (size_t i = 0; i < s.badges.size(); i++)
        badges |= s.badges[i] ? 1 << i : 0;
    json mons = json::array();
    for (const Mon& m : s.mons)
    {
        // Standardwerte weglassen – der Stand geht bei jeder Änderung übers Netz
        json j = {{"key", m.key}, {"sp", m.species}, {"lv", m.level}, {"gender", m.gender}, {"area", m.area},
                  {"slot", m.slot}, {"met", m.met}, {"metLv", m.metLevel}, {"ball", m.ball}, {"hp", m.hp},
                  {"maxHp", m.maxHp}};
        if (m.form) j["form"] = m.form;
        if (!m.nick.empty()) j["nick"] = m.nick;
        if (m.shiny) j["shiny"] = true;
        if (m.egg) j["egg"] = true;
        if (!m.own) j["traded"] = true;
        if (m.box >= 0) j["box"] = m.box;
        if (m.eggMet) j["eggMet"] = m.eggMet;
        if (m.metDate.year) j["metDate"] = dateJson(m.metDate);
        if (m.eggDate.year) j["eggDate"] = dateJson(m.eggDate);
        if (m.fate != "alive") j["fate"] = m.fate;
        if (m.deathLevel) j["deathLv"] = m.deathLevel;
        if (m.status) j["status"] = m.status;
        mons.push_back(std::move(j));
    }
    return {{"name", s.name}, {"tid", s.tid}, {"sid", s.sid}, {"game", s.game}, {"playTime", s.playTime},
            {"badges", badges}, {"champion", s.champion}, {"mons", std::move(mons)}};
}

std::optional<Side> sideFromJson(const json& j)
{
    if (!j.is_object() || !j.contains("tid"))
        return std::nullopt;
    Side s;
    s.name = text(j, "name", 40);
    s.tid = num(j, "tid", 0, 65535, 0);
    s.sid = num(j, "sid", 0, 65535, 0);
    s.game = text(j, "game", 20);
    if (s.game.empty())
        s.game = "platinum";
    s.playTime = num(j, "playTime", 0, 999 * 3600 + 59 * 60 + 59, 0);
    const int badges = num(j, "badges", 0, 255, 0);
    for (size_t i = 0; i < s.badges.size(); i++)
        s.badges[i] = badges & (1 << i);
    s.champion = flag(j, "champion");
    const auto mons = j.find("mons");
    if (mons != j.end() && mons->is_array())
    {
        std::set<std::string> keys;
        for (const json& mj : *mons)
        {
            if (s.mons.size() >= MAX_MONS)
                break;
            auto m = monFromJson(mj);
            if (m && keys.insert(m->key).second)   // doppelte Schlüssel: der erste gilt
                s.mons.push_back(std::move(*m));
        }
    }
    return s;
}

std::vector<soul::Entry> linkEntries(const Side& s)
{
    std::vector<soul::Entry> out;
    for (size_t i = 0; i < s.mons.size(); i++)
    {
        const Mon& m = s.mons[i];
        if (m.fate == "gone")
            continue;
        soul::Entry e;
        e.key = m.key;
        e.own = m.own;
        e.order = int(i);
        e.status = m.fate == "dead" ? soul::Status::Dead
                 : m.area == "team" ? soul::Status::Team
                 : m.area == "daycare" ? soul::Status::Daycare
                 : soul::Status::Box;
        e.met = m.met;
        e.eggMet = m.eggMet;
        e.metLevel = m.metLevel;
        e.metDate = m.metDate;
        e.eggDate = m.eggDate;
        e.autoLink = !m.shiny;
        out.push_back(std::move(e));
    }
    return out;
}

Links computeLinks(const Shared& s)
{
    Links l;
    if (s.sides[0]) l.A = linkEntries(*s.sides[0]);
    if (s.sides[1]) l.B = linkEntries(*s.sides[1]);
    std::set<std::string> gone;
    for (const auto& side : s.sides)
        if (side)
            for (const Mon& m : side->mons)
                if (m.fate == "gone")
                    gone.insert(m.key);
    for (const auto& kv : s.pins)
    {
        if (gone.count(kv.first))
            continue;
        if (kv.second.kind == soul::Pin::Partner && gone.count(kv.second.partner))
            continue;   // Partner verschwunden → zurück auf automatisch
        l.pins.insert(kv);
    }

    // Feste Paare: nur wenn beide da sind und auf verschiedenen Seiten stehen; widersprechen sich zwei, gilt das erste
    std::set<std::string> keysA, keysB;
    for (const soul::Entry& e : l.A) keysA.insert(e.key);
    for (const soul::Entry& e : l.B) keysB.insert(e.key);
    for (const std::string& id : s.locks)
    {
        const size_t bar = id.find('|');
        if (bar == std::string::npos)
            continue;
        std::string x = id.substr(0, bar), y = id.substr(bar + 1);
        if (!keysA.count(x))
            std::swap(x, y);
        if (!keysA.count(x) || !keysB.count(y) || l.locked.count(x) || l.locked.count(y))
            continue;
        l.locked[x] = y;
        l.locked[y] = x;
    }
    for (const auto& kv : l.locked)
        l.pins[kv.first] = {soul::Pin::Partner, kv.second};

    l.result = soul::compute(l.A, l.B, l.pins);
    return l;
}

std::optional<LinkEdit> linkAction(const Shared& s, const std::string& act, const std::string& a, const std::string& b)
{
    const Links l = computeLinks(s);
    auto find = [](const std::vector<soul::Entry>& list, const std::string& key) -> const soul::Entry* {
        for (const soul::Entry& e : list)
            if (e.key == key)
                return &e;
        return nullptr;
    };
    const soul::Entry* inA = find(l.A, a);
    const soul::Entry* ea = inA ? inA : find(l.B, a);
    if (!ea || l.locked.count(a))
        return std::nullopt;
    const bool two = act == "confirm" || act == "link" || act == "unlink";
    const soul::Entry* eb = nullptr;
    if (two)
    {
        eb = find(inA ? l.B : l.A, b);
        if (!eb || l.locked.count(b))
            return std::nullopt;
    }

    LinkEdit out{s.pins, s.locks};
    const std::string partner = soul::partnerOf(l.result, l.A, l.B, a);
    if (act == "confirm")
    {
        if (partner != b)
            return std::nullopt;
        out.pins = soul::confirm(out.pins, a, b);
    }
    else if (act == "link")
    {
        out.pins = soul::link(out.pins, l.result, l.A, l.B, a, b);
        if (!ea->autoLink || !eb->autoLink)   // Shiny: frei gewählt, danach fest
            out.locks.insert(soul::pairId(a, b));
    }
    else if (act == "unlink")
    {
        if (partner != b)
            return std::nullopt;
        out.pins = soul::unlink(out.pins, a, b);
    }
    else if (act == "none")
    {
        // wie Hub „Keinen Partner“: Paar trennen, sonst bewusst ohne Partner
        if (!partner.empty())
            out.pins = soul::unlink(out.pins, a, partner);
        else
            out.pins[a] = {soul::Pin::Blocked, {}};
    }
    else if (act == "ignore")
        out.pins = soul::ignore(out.pins, l.result, l.A, l.B, a);
    else if (act == "restore")
        out.pins = soul::restore(out.pins, a);
    else
        return std::nullopt;
    return out;
}

json pinsToJson(const soul::Pins& p)
{
    json out = json::object();
    for (const auto& kv : p)
    {
        switch (kv.second.kind)
        {
        case soul::Pin::Partner: out[kv.first] = kv.second.partner; break;
        case soul::Pin::Blocked: out[kv.first] = nullptr; break;
        case soul::Pin::Ignored: out[kv.first] = "x"; break;
        }
    }
    return out;
}

soul::Pins pinsFromJson(const json& j)
{
    soul::Pins out;
    if (!j.is_object())
        return out;
    for (auto it = j.begin(); it != j.end() && out.size() < 4000; ++it)
    {
        if (!validKey(it.key()))
            continue;
        const json& v = it.value();
        if (v.is_null())
            out[it.key()] = {soul::Pin::Blocked, {}};
        else if (v.is_string() && v.get_ref<const std::string&>() == "x")
            out[it.key()] = {soul::Pin::Ignored, {}};
        else if (v.is_string() && validKey(v.get_ref<const std::string&>()))
            out[it.key()] = {soul::Pin::Partner, v.get<std::string>()};
    }
    return out;
}

json sharedToJson(const Shared& s)
{
    json sides = json::object();
    for (size_t i = 0; i < s.sides.size(); i++)
        if (s.sides[i])
            sides[std::to_string(i + 1)] = sideToJson(*s.sides[i]);
    json j = {{"app", APP}, {"v", VERSION}, {"sides", std::move(sides)}, {"pins", pinsToJson(s.pins)},
              {"locks", json(std::vector<std::string>(s.locks.begin(), s.locks.end()))}};
    if (!s.lastWriter.empty())
        j["lastWriter"] = s.lastWriter;
    return j;
}

std::optional<Shared> sharedFromJson(const json& j)
{
    if (!j.is_object())
        return std::nullopt;
    Shared s;
    if (j.empty())
        return s;   // frische Session ohne Stand
    const auto app = j.find("app");
    if (app == j.end() || !app->is_string() || app->get_ref<const std::string&>() != APP)
        return std::nullopt;   // Website-Session (team1, box1 …) oder fremd
    s.lastWriter = text(j, "lastWriter", 64);
    const auto sides = j.find("sides");
    if (sides != j.end() && sides->is_object())
        for (size_t i = 0; i < s.sides.size(); i++)
        {
            const auto side = sides->find(std::to_string(i + 1));
            if (side != sides->end())
                s.sides[i] = sideFromJson(*side);
        }
    if (const auto pins = j.find("pins"); pins != j.end())
        s.pins = pinsFromJson(*pins);
    if (const auto locks = j.find("locks"); locks != j.end() && locks->is_array())
        for (const json& l : *locks)
            if (l.is_string() && l.get_ref<const std::string&>().size() <= 90 && s.locks.size() < 1000)
            {
                const std::string& id = l.get_ref<const std::string&>();
                const size_t bar = id.find('|');
                if (bar != std::string::npos && validKey(id.substr(0, bar)) && validKey(id.substr(bar + 1)))
                    s.locks.insert(id);
            }
    return s;
}

Shared merge(const Shared* base, const Shared& local, const Shared& server, int mySlot)
{
    Shared out = server;
    out.lastWriter = local.lastWriter;
    if (mySlot == 1 || mySlot == 2)
        out.sides[size_t(mySlot - 1)] = local.sides[size_t(mySlot - 1)];

    // Pins wie Hub mergeMarks: je Schlüssel, der hier geändert wurde (gesetzt, geändert, entfernt), gilt der eigene
    const soul::Pins& b = base ? base->pins : local.pins;
    std::set<std::string> keys;
    for (const auto& kv : b) keys.insert(kv.first);
    for (const auto& kv : local.pins) keys.insert(kv.first);
    for (const std::string& k : keys)
    {
        const auto ib = b.find(k), il = local.pins.find(k);
        const bool inB = ib != b.end(), inL = il != local.pins.end();
        if (inB == inL && (!inB || ib->second == il->second))
            continue;   // hier nichts geändert → Datenbank
        if (inL)
            out.pins[k] = il->second;
        else
            out.pins.erase(k);
    }
    out.locks.insert(local.locks.begin(), local.locks.end());
    return out;
}

} // namespace nuzlocke::duo
