// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/run_state.h"
#include "nuzlocke/core/game_data.h"
#include "nuzlocke/core/encounters.h"
#include "nuzlocke/core/game_module.h"

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "nuzlocke/third_party/nlohmann/json.hpp"

namespace nuzlocke {

namespace {

using json = nlohmann::json;
namespace fs = std::filesystem;

// Starter erkennen wie Hub hub-save.js: Fangort des Starters (Platin 16 = Route 201, GameModule::starterMetLocation),
// Fanglevel 5, kein Ei-Ort, eigenes Pokémon
bool isStarter(const MonSnap& m, const std::string& game)
{
    const GameModule* module = moduleByKey(game.empty() ? "platinum" : game);
    return module && m.own && m.met == module->starterMetLocation() && m.metLevel == 5 && m.eggMet == 0 && !m.egg;
}

RunMon monFrom(const MonSnap& m, MonOrigin origin, int64_t nowMs, long long playTime)
{
    RunMon r;
    r.id = m.id;
    r.species = r.firstSpecies = m.species;
    r.nick = m.nick;
    r.level = m.level;
    r.origin = origin;
    r.met = m.met;
    r.metLevel = m.metLevel;
    r.eggMet = m.eggMet;
    r.ball = m.ball;
    r.metDate = m.metDate;
    r.firstSeenMs = nowMs;
    r.firstSeenPlayTime = playTime;
    return r;
}

template <typename E>
E parseEnum(const std::string& s, std::initializer_list<std::pair<const char*, E>> list, E fallback)
{
    for (const auto& [name, value] : list)
        if (s == name)
            return value;
    return fallback;
}

json dateJson(const Pk4Date& d) { return d.year ? json{d.year, d.month, d.day} : json(); }
Pk4Date dateFrom(const json& j)
{
    Pk4Date d;
    if (j.is_array() && j.size() == 3)
        d = {j[0].get<int>(), j[1].get<int>(), j[2].get<int>()};
    return d;
}

int countBadges(const std::array<bool, 8>& b)
{
    int n = 0;
    for (bool x : b)
        n += x;
    return n;
}

const char* areaName(MonArea a) { return a == MonArea::Party ? "party" : a == MonArea::Box ? "box" : "daycare"; }

json snapJson(const MonSnap& m)
{
    return {{"id", m.id}, {"species", m.species}, {"form", m.form}, {"nick", m.nick}, {"level", m.level}, {"hp", m.hp},
            {"maxHp", m.maxHp}, {"egg", m.egg}, {"shiny", m.shiny}, {"own", m.own}, {"ot", m.ot}, {"met", m.met},
            {"metLevel", m.metLevel}, {"eggMet", m.eggMet}, {"ball", m.ball}, {"metDate", dateJson(m.metDate)},
            {"area", areaName(m.area)}, {"box", m.box}, {"slot", m.slot}};
}

MonSnap snapFrom(const json& j)
{
    MonSnap m;
    m.id = j.value("id", "");
    m.species = j.value("species", 0);
    m.form = j.value("form", 0);
    m.nick = j.value("nick", "");
    m.level = j.value("level", 0);
    m.hp = j.value("hp", 0);
    m.maxHp = j.value("maxHp", 0);
    m.egg = j.value("egg", false);
    m.shiny = j.value("shiny", false);
    m.own = j.value("own", false);
    m.ot = j.value("ot", "");
    m.met = j.value("met", 0);
    m.metLevel = j.value("metLevel", 0);
    m.eggMet = j.value("eggMet", 0);
    m.ball = j.value("ball", 0);
    m.metDate = dateFrom(j.value("metDate", json()));
    m.area = parseEnum<MonArea>(j.value("area", ""), {{"party", MonArea::Party}, {"box", MonArea::Box}, {"daycare", MonArea::Daycare}}, MonArea::Box);
    m.box = j.value("box", -1);
    m.slot = j.value("slot", 0);
    return m;
}

json entryJson(const RunLogEntry& e)
{
    json j = {{"ms", e.ms}, {"pt", e.playTime}, {"type", e.type}};
    if (!e.id.empty()) j["id"] = e.id;
    if (e.species) j["species"] = e.species;
    if (!e.nick.empty()) j["nick"] = e.nick;
    if (e.level) j["level"] = e.level;
    if (e.from) j["from"] = e.from;
    if (e.met) j["met"] = e.met;
    if (e.metLevel) j["metLevel"] = e.metLevel;
    if (e.ball) j["ball"] = e.ball;
    if (e.bit >= 0) j["bit"] = e.bit;
    if (e.map >= 0) j["map"] = e.map;
    if (!e.note.empty()) j["note"] = e.note;
    j["badges"] = e.badges;
    return j;
}

json encounterJson(const RunEncounter& e)
{
    json foes = json::array();
    for (const RunEncounter::Foe& f : e.foes)
    {
        json fj = {{"id", f.id}, {"species", f.species}, {"level", f.level}};
        if (f.form) fj["form"] = f.form;
        if (f.shiny) fj["shiny"] = true;
        foes.push_back(fj);
    }
    return {{"ms", e.ms}, {"pt", e.playTime}, {"map", e.map}, {"loc", e.loc}, {"kind", e.kind}, {"result", e.result},
            {"foes", foes}, {"badges", e.badges}};
}

RunEncounter encounterFrom(const json& j)
{
    RunEncounter e;
    e.ms = j.value("ms", int64_t(0));
    e.playTime = j.value("pt", 0LL);
    e.map = j.value("map", -1);
    e.loc = j.value("loc", 0);
    e.kind = j.value("kind", "wild");
    e.result = j.value("result", "unknown");
    e.badges = j.value("badges", 0);
    if (j.contains("foes") && j["foes"].is_array())
        for (const json& f : j["foes"])
            e.foes.push_back({f.value("id", ""), f.value("species", 0), f.value("form", 0), f.value("level", 0), f.value("shiny", false)});
    return e;
}

RunLogEntry entryFrom(const json& j)
{
    RunLogEntry e;
    e.ms = j.value("ms", int64_t(0));
    e.playTime = j.value("pt", 0LL);
    e.type = j.value("type", "");
    e.id = j.value("id", "");
    e.species = j.value("species", 0);
    e.nick = j.value("nick", "");
    e.level = j.value("level", 0);
    e.from = j.value("from", 0);
    e.met = j.value("met", 0);
    e.metLevel = j.value("metLevel", 0);
    e.ball = j.value("ball", 0);
    e.bit = j.value("bit", -1);
    e.badges = j.value("badges", 0);
    e.map = j.value("map", -1);
    e.note = j.value("note", "");
    return e;
}

} // namespace

const char* originName(MonOrigin o)
{
    switch (o)
    {
    case MonOrigin::Baseline: return "baseline";
    case MonOrigin::Starter: return "starter";
    case MonOrigin::Catch: return "catch";
    case MonOrigin::Gift: return "gift";
    case MonOrigin::Egg: return "egg";
    }
    return "?";
}

const char* fateName(MonFate f)
{
    return f == MonFate::Alive ? "alive" : f == MonFate::Dead ? "dead" : "gone";
}

std::string RunState::fileStem() const
{
    std::string n;
    for (char c : name)
        n += (std::isalnum(static_cast<unsigned char>(c)) && static_cast<unsigned char>(c) < 128) || c == '-' || c == '_' ? c : '_';
    if (n.empty())
        n = "Trainer";
    // Andere Spiele als Platin mit Spiel vorn – sonst überschriebe ein Run mit gleichem Namen und gleichen IDs die
    // Datei des anderen Spiels. Platin bleibt ohne (alte Dateien laden weiter).
    std::string prefix;
    if (!game.empty() && game != "platinum")
        for (char c : game)
            if (std::isalnum(static_cast<unsigned char>(c)) && static_cast<unsigned char>(c) < 128)
                prefix += c;
    return (prefix.empty() ? "" : prefix + "-") + n + "-" + std::to_string(tid) + "-" + std::to_string(sid);
}

int RunState::countFate(MonFate f) const
{
    int n = 0;
    for (const auto& [id, m] : mons)
        n += m.fate == f;
    return n;
}

std::string runToJson(const RunState& r)
{
    json mons = json::object();
    for (const auto& [id, m] : r.mons)
    {
        json j = {{"species", m.species}, {"firstSpecies", m.firstSpecies}, {"nick", m.nick}, {"level", m.level},
                  {"origin", originName(m.origin)}, {"met", m.met}, {"metLevel", m.metLevel}, {"eggMet", m.eggMet},
                  {"ball", m.ball}, {"metDate", dateJson(m.metDate)}, {"firstSeenMs", m.firstSeenMs},
                  {"firstSeenPlayTime", m.firstSeenPlayTime}, {"fate", fateName(m.fate)}};
        if (m.fate == MonFate::Dead)
        {
            j["death"] = {{"ms", m.deathMs}, {"playTime", m.deathPlayTime}, {"level", m.deathLevel}, {"species", m.deathSpecies}};
            if (m.deathMap >= 0)
                j["death"]["map"] = m.deathMap;
        }
        if (m.missingSince >= 0)
            j["missingSince"] = m.missingSince;
        if (!m.linkPartner.empty())
            j["linkPartner"] = m.linkPartner;
        if (!m.linkSpared.empty())
            j["linkSpared"] = m.linkSpared;
        if (!m.wrongEvo.empty())
            j["wrongEvo"] = m.wrongEvo;
        if (!m.wrongEvoText.empty())
            j["wrongEvoText"] = m.wrongEvoText;
        mons[id] = j;
    }
    json last = json::array();
    for (const MonSnap& m : r.last.mons)
        last.push_back(snapJson(m));
    json encounters = json::array();
    for (const RunEncounter& e : r.encounters)
        encounters.push_back(encounterJson(e));
    const json out = {
        {"format", 1}, {"game", r.game}, {"trainer", {{"name", r.name}, {"tid", r.tid}, {"sid", r.sid}}},
        {"createdMs", r.createdMs}, {"playTime", r.playTime}, {"badges", r.badges}, {"mons", mons},
        {"encounters", encounters},
        {"last", r.haveLast ? json{{"time", r.last.time}, {"badges", r.last.badges}, {"mons", last}} : json()},
    };
    return out.dump(1);
}

bool runFromJson(const std::string& text, RunState& r, std::string* error)
{
    try
    {
        const json j = json::parse(text);
        if (j.value("format", 0) != 1)
            throw std::runtime_error("unbekanntes Format");
        r = RunState();
        r.game = j.value("game", "platinum");
        const json& t = j.at("trainer");
        r.name = t.value("name", "");
        r.tid = t.value("tid", 0);
        r.sid = t.value("sid", 0);
        r.createdMs = j.value("createdMs", int64_t(0));
        r.playTime = j.value("playTime", 0LL);
        if (j.contains("badges"))
            r.badges = j["badges"].get<std::array<bool, 8>>();
        for (auto it = j.at("mons").begin(); it != j.at("mons").end(); ++it)
        {
            const json& m = it.value();
            RunMon rm;
            rm.id = it.key();
            rm.species = m.value("species", 0);
            rm.firstSpecies = m.value("firstSpecies", rm.species);
            rm.nick = m.value("nick", "");
            rm.level = m.value("level", 0);
            rm.origin = parseEnum<MonOrigin>(m.value("origin", ""), {{"baseline", MonOrigin::Baseline}, {"starter", MonOrigin::Starter},
                                             {"catch", MonOrigin::Catch}, {"gift", MonOrigin::Gift}, {"egg", MonOrigin::Egg}}, MonOrigin::Baseline);
            rm.met = m.value("met", 0);
            rm.metLevel = m.value("metLevel", 0);
            rm.eggMet = m.value("eggMet", 0);
            rm.ball = m.value("ball", 0);
            rm.metDate = dateFrom(m.value("metDate", json()));
            rm.firstSeenMs = m.value("firstSeenMs", int64_t(0));
            rm.firstSeenPlayTime = m.value("firstSeenPlayTime", 0LL);
            rm.fate = parseEnum<MonFate>(m.value("fate", ""), {{"alive", MonFate::Alive}, {"dead", MonFate::Dead}, {"gone", MonFate::Gone}}, MonFate::Alive);
            if (m.contains("death"))
            {
                const json& d = m["death"];
                rm.deathMs = d.value("ms", int64_t(0));
                rm.deathPlayTime = d.value("playTime", 0LL);
                rm.deathLevel = d.value("level", 0);
                rm.deathSpecies = d.value("species", 0);
                rm.deathMap = d.value("map", -1);
            }
            rm.missingSince = m.value("missingSince", -1LL);
            rm.linkPartner = m.value("linkPartner", std::string());
            rm.linkSpared = m.value("linkSpared", std::string());
            rm.wrongEvo = m.value("wrongEvo", std::string());
            rm.wrongEvoText = m.value("wrongEvoText", std::string());
            r.mons[rm.id] = rm;
        }
        if (j.contains("encounters") && j["encounters"].is_array())
            for (const json& e : j["encounters"])
                r.encounters.push_back(encounterFrom(e));
        if (j.contains("last") && j["last"].is_object())
        {
            const json& l = j["last"];
            r.last.game = r.game;
            r.last.name = r.name;
            r.last.tid = r.tid;
            r.last.sid = r.sid;
            r.last.time = l.value("time", 0LL);
            if (l.contains("badges"))
                r.last.badges = l["badges"].get<std::array<bool, 8>>();
            for (const json& m : l.at("mons"))
            {
                MonSnap ms = snapFrom(m);
                r.last.index[ms.id] = r.last.mons.size();
                r.last.mons.push_back(std::move(ms));
            }
            r.haveLast = true;
        }
        return true;
    }
    catch (const std::exception& e)
    {
        if (error)
            *error = e.what();
        return false;
    }
}

RunLogEntry RunTracker::entry(const std::string& type, const MonSnap& m, int64_t nowMs) const
{
    RunLogEntry e;
    e.ms = nowMs;
    e.playTime = run.playTime;
    e.type = type;
    e.id = m.id;
    e.species = m.species;
    e.nick = m.nick;
    e.level = m.level;
    return e;
}

void RunTracker::add(std::vector<RunLogEntry>& out, RunLogEntry e)
{
    e.badges = badgeCount;
    run.log.push_back(e);
    out.push_back(std::move(e));
    changed = true;
}

void RunTracker::openRun(const RunSnapshot& snap, int64_t nowMs, std::vector<RunLogEntry>& out)
{
    RunState probe;
    probe.game = snap.game;
    probe.name = snap.name;
    probe.tid = snap.tid;
    probe.sid = snap.sid;
    const std::string stem = probe.fileStem();

    // Gibt es den Run schon (frühere Sitzung)? Dann laden – samt Protokoll und letztem Abzug.
    if (!storage.empty())
    {
        const fs::path file = fs::u8path(storage) / fs::u8path(stem + ".json");
        std::ifstream in(file, std::ios::binary);
        RunState loaded;
        if (in)
        {
            std::stringstream text;
            text << in.rdbuf();
            if (runFromJson(text.str(), loaded) && loaded.game == snap.game && loaded.tid == snap.tid && loaded.sid == snap.sid)
            {
                std::ifstream log(fs::u8path(storage) / fs::u8path(stem + ".events.jsonl"), std::ios::binary);
                std::string line;
                while (std::getline(log, line))
                    if (!line.empty())
                        try { loaded.log.push_back(entryFrom(json::parse(line))); } catch (...) { }
                run = std::move(loaded);
                have = true;
                changed = false;
                logWritten = run.log.size();
                return;
            }
        }
    }

    // Neuer Run: Grundstand übernehmen – keine Ereignisse (sonst wäre beim ersten Start alles „gefangen“)
    run = RunState();
    run.game = snap.game;
    run.name = snap.name;
    run.tid = snap.tid;
    run.sid = snap.sid;
    run.createdMs = nowMs;
    run.playTime = snap.time;
    run.badges = snap.badges;
    for (const MonSnap& m : snap.mons)
        run.mons[m.id] = monFrom(m, isStarter(m, snap.game) ? MonOrigin::Starter : MonOrigin::Baseline, nowMs, snap.time);
    run.last = snap;
    run.haveLast = true;
    have = true;
    logWritten = 0;
    badgeCount = countBadges(snap.badges);
    RunLogEntry e;
    e.ms = nowMs;
    e.playTime = snap.time;
    e.type = "start";
    e.from = int(snap.mons.size());
    add(out, e);
}

std::vector<RunLogEntry> RunTracker::update(const RunSnapshot& snap, int64_t nowMs, const GameData* data)
{
    std::vector<RunLogEntry> out;
    std::vector<RunEvent> evolved;   // falsch entwickelt? – erst prüfen, wenn alle Arten auf dem neuen Stand sind
    const bool same = have && run.game == snap.game && run.tid == snap.tid && run.sid == snap.sid && run.name == snap.name;
    if (!same)
    {
        if (have)
            flush();
        openRun(snap, nowMs, out);
        if (!out.empty())
            return out;            // neuer Run: Grundstand, fertig
        if (!run.haveLast)
        {
            run.last = snap;
            run.haveLast = true;
            changed = true;
            return out;
        }
        // geladener Run: weiter unten mit seinem letzten Abzug vergleichen (Fänge zwischen zwei Sitzungen)
    }

    badgeCount = countBadges(snap.badges);
    const std::vector<RunEvent> events = diffSnapshots(run.last, snap);
    const bool rewind = events.size() == 1 && events[0].type == EventType::Rewind;
    if (rewind)
    {
        // Älterer Stand geladen (Savestate): nicht vergleichen – Tote bleiben tot, fehlende Pokémon nicht „weg“
        RunLogEntry e;
        e.ms = nowMs;
        e.playTime = snap.time;
        e.type = "rewind";
        e.from = int(events[0].fromTime);
        add(out, e);
    }
    else
    {
        run.playTime = snap.time;
        for (const RunEvent& ev : events)
        {
            const MonSnap& m = ev.mon;
            switch (ev.type)
            {
            case EventType::Badge:
            {
                RunLogEntry e;
                e.ms = nowMs;
                e.playTime = snap.time;
                e.type = "badge";
                e.bit = ev.bit;
                add(out, e);
                break;
            }
            case EventType::Catch:
            case EventType::Gift:
            case EventType::Egg:
            {
                auto it = run.mons.find(m.id);
                if (it != run.mons.end())
                {
                    // Bekannt (war am Cursor im PC, getauscht und zurück …): nie ein neuer Fang
                    it->second.missingSince = -1;
                    if (it->second.fate == MonFate::Gone)
                        it->second.fate = MonFate::Alive;
                    break;
                }
                const MonOrigin origin = ev.type == EventType::Egg ? MonOrigin::Egg
                                       : ev.type == EventType::Gift ? MonOrigin::Gift
                                       : isStarter(m, snap.game) ? MonOrigin::Starter : MonOrigin::Catch;
                run.mons[m.id] = monFrom(m, origin, nowMs, snap.time);
                RunLogEntry e = entry(originName(origin), m, nowMs);
                e.met = m.eggMet ? m.eggMet : m.met;
                e.metLevel = m.metLevel;
                e.ball = m.ball;
                add(out, e);
                break;
            }
            case EventType::Faint:
            {
                auto it = run.mons.find(m.id);
                if (it == run.mons.end())
                    it = run.mons.emplace(m.id, monFrom(m, MonOrigin::Catch, nowMs, snap.time)).first;
                RunMon& rm = it->second;
                if (rm.fate == MonFate::Dead)
                    break;
                rm.fate = MonFate::Dead;
                rm.deathMs = nowMs;
                rm.deathPlayTime = snap.time;
                rm.deathLevel = m.level;
                rm.deathSpecies = m.species;
                rm.deathMap = snap.map;
                RunLogEntry e = entry("death", m, nowMs);
                e.map = snap.map;
                add(out, e);
                break;
            }
            case EventType::Hatch:
            {
                RunLogEntry e = entry("hatch", m, nowMs);
                e.met = m.met;
                add(out, e);
                break;
            }
            case EventType::Evolve:
            {
                RunLogEntry e = entry("evolve", m, nowMs);
                e.from = ev.from;
                add(out, e);
                evolved.push_back(ev);
                break;
            }
            case EventType::Level:
            {
                RunLogEntry e = entry("level", m, nowMs);
                e.from = ev.from;
                add(out, e);
                break;
            }
            case EventType::Gone:
            {
                auto it = run.mons.find(m.id);
                if (it != run.mons.end() && it->second.missingSince < 0)
                    it->second.missingSince = snap.time;
                break;
            }
            default:   // Heal (tot bleibt tot), Move: nur Zustand, kein Protokoll
                break;
            }
        }
    }

    // Was jetzt da ist: zuletzt gesehener Stand, fehlt nicht mehr
    for (const MonSnap& m : snap.mons)
    {
        auto it = run.mons.find(m.id);
        if (it == run.mons.end())
            continue;
        RunMon& rm = it->second;
        rm.missingSince = -1;
        if (rm.fate == MonFate::Gone)
            rm.fate = MonFate::Alive;
        rm.species = m.species;
        rm.nick = m.nick;
        rm.level = m.level;
    }
    // Falsch entwickelt (in eine gesperrte Art) → sofort tot, wie ein K.O. (Nico 13.12.2026)
    for (const RunEvent& ev : evolved)
    {
        auto it = data ? run.mons.find(ev.mon.id) : run.mons.end();
        if (it == run.mons.end() || it->second.fate != MonFate::Alive)
            continue;
        const WrongEvolution wrong = wrongEvolution(*data, run, ev.mon.id, ev.from, ev.mon.species);
        if (wrong.why.empty())
            continue;
        RunMon& rm = it->second;
        rm.fate = MonFate::Dead;
        rm.deathMs = nowMs;
        rm.deathPlayTime = snap.time;
        rm.deathLevel = ev.mon.level;
        rm.deathSpecies = ev.mon.species;
        rm.deathMap = snap.map;
        rm.wrongEvo = wrong.why;
        rm.wrongEvoText = wrong.text;
        RunLogEntry e = entry("death", ev.mon, nowMs);
        e.from = 3;
        e.map = snap.map;
        e.note = wrong.text;
        add(out, e);
    }
    if (!rewind)
        checkGone(snap.time, nowMs, out);
    run.playTime = snap.time;
    run.badges = snap.badges;
    run.last = snap;
    run.haveLast = true;
    changed = true;
    return out;
}

void RunTracker::checkGone(long long playTime, int64_t nowMs, std::vector<RunLogEntry>& out)
{
    for (auto& [id, rm] : run.mons)
    {
        if (rm.missingSince < 0 || playTime - rm.missingSince < GONE_AFTER)
            continue;
        rm.missingSince = -1;
        if (rm.fate == MonFate::Gone)
            continue;
        RunLogEntry e;
        e.ms = nowMs;
        e.playTime = playTime;
        e.type = "gone";
        e.id = id;
        e.species = rm.species;
        e.nick = rm.nick;
        e.level = rm.level;
        e.from = rm.fate == MonFate::Dead ? 1 : 0;   // 1 = war tot (freigelassen) – bleibt tot (Friedhof)
        if (rm.fate == MonFate::Alive)
            rm.fate = MonFate::Gone;
        add(out, e);
    }
}

std::vector<RunLogEntry> RunTracker::tick(long long playTime, int64_t nowMs)
{
    std::vector<RunLogEntry> out;
    badgeCount = countBadges(run.badges);
    if (have && playTime >= run.playTime)
        checkGone(playTime, nowMs, out);
    return out;
}

bool RunTracker::revive(const std::string& id, int64_t nowMs, int from)
{
    auto it = have ? run.mons.find(id) : run.mons.end();
    if (it == run.mons.end() || it->second.fate != MonFate::Dead)
        return false;
    RunMon& rm = it->second;
    badgeCount = countBadges(run.badges);
    rm.fate = MonFate::Alive;
    rm.deathMs = 0;
    rm.deathPlayTime = 0;
    rm.deathMap = -1;
    if (from == 0 && !rm.linkPartner.empty())
        rm.linkSpared = rm.linkPartner;   // von Hand: der Spieler will es lebendig – derselbe Partner tötet es nicht nochmal
    rm.linkPartner.clear();
    rm.wrongEvo.clear();
    rm.wrongEvoText.clear();
    RunLogEntry e;
    e.ms = nowMs;
    e.playTime = run.playTime;
    e.type = "revive";
    e.id = id;
    e.species = rm.species;
    e.nick = rm.nick;
    e.level = rm.level;
    e.from = from;
    std::vector<RunLogEntry> ignored;
    add(ignored, e);
    return true;
}

bool RunTracker::encounter(RunEncounter e)
{
    if (!have)
        return false;
    e.playTime = run.playTime;
    e.badges = countBadges(run.badges);
    run.encounters.push_back(std::move(e));
    changed = true;
    return true;
}

bool RunTracker::markDead(const std::string& id, int64_t nowMs, const std::string& linkPartner)
{
    auto it = have ? run.mons.find(id) : run.mons.end();
    if (it == run.mons.end() || it->second.fate != MonFate::Alive)
        return false;
    RunMon& rm = it->second;
    badgeCount = countBadges(run.badges);
    rm.fate = MonFate::Dead;
    rm.deathMs = nowMs;
    rm.deathPlayTime = run.playTime;
    rm.deathMap = -1;                       // von Hand / Soul Link: Ort unbekannt
    rm.deathLevel = rm.level;
    rm.deathSpecies = rm.species;
    rm.linkPartner = linkPartner;
    RunLogEntry e;
    e.ms = nowMs;
    e.playTime = run.playTime;
    e.type = "death";
    e.id = id;
    e.species = rm.species;
    e.nick = rm.nick;
    e.level = rm.level;
    e.from = linkPartner.empty() ? 1 : 2;            // 1 = von Hand markiert, 2 = Soul Link
    std::vector<RunLogEntry> ignored;
    add(ignored, e);
    return true;
}

bool RunTracker::flush()
{
    if (!have || storage.empty() || !changed)
        return true;
    std::error_code ec;
    const fs::path dir = fs::u8path(storage);
    fs::create_directories(dir, ec);
    const std::string stem = run.fileStem();
    const fs::path file = dir / fs::u8path(stem + ".json");
    const fs::path tmp = dir / fs::u8path(stem + ".json.tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << runToJson(run);
        if (!out)
            return false;
    }
    // Erst vollständig in .tmp, dann ersetzen – ein Abbruch mitten im Schreiben zerstört nie den letzten Stand
    fs::remove(file, ec);
    fs::rename(tmp, file, ec);
    if (ec)
        return false;
    if (logWritten < run.log.size())
    {
        std::ofstream log(dir / fs::u8path(stem + ".events.jsonl"), std::ios::binary | std::ios::app);
        for (size_t i = logWritten; i < run.log.size(); i++)
            log << entryJson(run.log[i]).dump() << "\n";
        if (!log)
            return false;
        logWritten = run.log.size();
    }
    changed = false;
    return true;
}

std::string describeEntry(const RunLogEntry& e, const GameData& d)
{
    auto species = [&](int id) { return id > 0 && id <= d.speciesCount() ? d.species[id].de : "#" + std::to_string(id); };
    const std::string name = e.nick.empty() ? species(e.species) : e.nick;
    auto place = [&](int id) { const NamePair* n = d.metLocation(id); return n ? n->de : std::string("?"); };
    auto item = [&](int id) { return id > 0 && id < int(d.items.size()) ? d.items[id].de : std::string(); };
    const std::string lv = e.level ? " (Lv " + std::to_string(e.level) + ")" : "";
    if (e.type == "start") return "Run begonnen – Grundstand mit " + std::to_string(e.from) + " Pokémon übernommen";
    if (e.type == "catch") return "Gefangen: " + species(e.species) + lv + " auf " + place(e.met) + (e.ball ? " im " + item(e.ball) : "");
    if (e.type == "starter") return "Starter: " + species(e.species) + lv;
    if (e.type == "gift") return "Erhalten: " + species(e.species) + lv + (e.met ? " in " + place(e.met) : "");
    if (e.type == "egg") return "Ei erhalten" + (e.met ? " in " + place(e.met) : "");
    if (e.type == "death")
    {
        const NamePair* at = d.mapLocation(e.map);
        return "Tod: " + name + lv + (at ? " auf " + at->de : "")
             + (e.from == 1 ? " – von Hand markiert" : e.from == 2 ? " – Soul Link (Partner gestorben)"
                : e.from == 3 ? (e.note.empty() ? " – falsch entwickelt (gesperrte Art)" : " – falsch entwickelt: " + e.note) : "");
    }
    if (e.type == "revive") return "Tod zurückgenommen: " + name + (e.from == 2 ? " – Soul Link (Partner lebt wieder)" : e.from == 3 ? " – vom Partner im Duo" : "");
    if (e.type == "hatch") return "Geschlüpft: " + species(e.species);
    if (e.type == "evolve") return "Entwickelt: " + (e.nick.empty() ? "" : e.nick + " – ") + species(e.from) + " → " + species(e.species);
    if (e.type == "level") return "Level: " + name + " " + std::to_string(e.from) + " → " + std::to_string(e.level);
    if (e.type == "badge") return "Orden Nr. " + std::to_string(e.bit + 1);
    if (e.type == "gone") return "Verschwunden: " + name + lv + (e.from == 1 ? " – war tot" : "");
    if (e.type == "rewind")
    {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%lld:%02lld", e.playTime / 3600, e.playTime / 60 % 60);
        return std::string("Älterer Stand geladen (Savestate?) – Spielzeit zurück auf ") + buf;
    }
    return e.type;
}

} // namespace nuzlocke
