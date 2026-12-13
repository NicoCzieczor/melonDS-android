// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/tracker.h"
#include "nuzlocke/core/save_block.h"

namespace nuzlocke {

const MonSnap* RunSnapshot::find(const std::string& id) const
{
    auto it = index.find(id);
    return it == index.end() ? nullptr : &mons[it->second];
}

RunSnapshot makeSnapshot(const SaveContents& s)
{
    RunSnapshot out;
    const TrainerInfo& t = s.trainer;
    out.name = t.name;
    out.tid = t.tid;
    out.sid = t.sid;
    out.time = t.playTime.totalSeconds();
    out.badges = t.badges;
    out.map = s.map;
    if (!s.game.empty())
        out.game = s.game;

    auto add = [&](const Pokemon& m, MonArea area, int box, int slot, int level) {
        std::string id = m.key();
        if (out.index.count(id))
        {
            // Doppelgänger mit gleicher Kennung (geklont, Ninjatom) durchzählen, damit keiner verloren geht
            int n = 2;
            while (out.index.count(m.key() + "#" + std::to_string(n)))
                n++;
            id = m.key() + "#" + std::to_string(n);
        }
        MonSnap ms;
        ms.id = id;
        ms.species = m.species;
        ms.form = m.form;
        ms.nick = m.nicknamed ? m.nickname : std::string();
        ms.level = level;
        ms.hp = m.hp;
        ms.maxHp = m.stats[0];
        ms.egg = m.egg;
        ms.shiny = m.shiny;
        ms.own = m.tid == t.tid && m.sid == t.sid;
        ms.ot = m.otName;
        ms.met = m.metLocation;
        ms.metLevel = m.metLevel;
        ms.eggMet = m.eggLocation;
        ms.ball = m.ball;
        ms.metDate = m.metDate;
        ms.area = area;
        ms.box = box;
        ms.slot = slot;
        out.index[id] = out.mons.size();
        out.mons.push_back(std::move(ms));
    };

    for (size_t i = 0; i < s.party.size(); i++)
        add(s.party[i], MonArea::Party, -1, int(i), s.party[i].level);
    for (size_t b = 0; b < s.boxes.size(); b++)
        for (size_t i = 0; i < s.boxes[b].mons.size(); i++)
            if (s.boxes[b].mons[i])
                add(*s.boxes[b].mons[i], MonArea::Box, int(b), int(i), s.boxes[b].mons[i]->level);
    for (size_t i = 0; i < s.daycare.size(); i++)
        add(s.daycare[i].mon, MonArea::Daycare, -1, int(i), s.daycare[i].levelNow ? s.daycare[i].levelNow : s.daycare[i].mon.level);
    return out;
}

bool sameRun(const RunSnapshot& a, const RunSnapshot& b)
{
    return a.game == b.game && a.tid == b.tid && a.sid == b.sid && a.name == b.name;
}

namespace {

// Besiegt = im Team, kein Ei, 0 KP
bool down(const MonSnap& m) { return m.area == MonArea::Party && !m.egg && m.hp == 0; }

} // namespace

SnapshotCounts counts(const RunSnapshot& s)
{
    SnapshotCounts c;
    for (const MonSnap& m : s.mons)
    {
        (m.area == MonArea::Party ? c.party : m.area == MonArea::Box ? c.box : c.daycare)++;
        if (down(m))
            c.fainted++;
    }
    for (bool b : s.badges)
        c.badges += b;
    return c;
}

const char* eventName(EventType t)
{
    switch (t)
    {
    case EventType::Switch: return "switch";
    case EventType::Rewind: return "rewind";
    case EventType::Badge: return "badge";
    case EventType::Catch: return "catch";
    case EventType::Gift: return "gift";
    case EventType::Egg: return "egg";
    case EventType::Faint: return "faint";
    case EventType::Heal: return "heal";
    case EventType::Hatch: return "hatch";
    case EventType::Evolve: return "evolve";
    case EventType::Level: return "level";
    case EventType::Move: return "move";
    case EventType::Gone: return "gone";
    }
    return "?";
}

std::vector<RunEvent> diffSnapshots(const RunSnapshot& a, const RunSnapshot& b)
{
    std::vector<RunEvent> ev, late;
    auto event = [](EventType type, const MonSnap& m) {
        RunEvent e;
        e.type = type;
        e.mon = m;
        return e;
    };

    if (!sameRun(a, b))
        return {RunEvent{}};   // Switch
    // Spielzeit läuft rückwärts: ein älterer Stand wurde geladen (Savestate, Sicherung) – nicht vergleichen, sonst
    // gälten später gefangene Pokémon als „freigelassen“
    if (b.time < a.time)
    {
        RunEvent e;
        e.type = EventType::Rewind;
        e.fromTime = a.time;
        e.toTime = b.time;
        return {e};
    }

    for (int bit = 0; bit < 8; bit++)
        if (b.badges[bit] && !a.badges[bit])
        {
            RunEvent e;
            e.type = EventType::Badge;
            e.bit = bit;
            ev.push_back(e);
        }

    for (const MonSnap& m : b.mons)
    {
        const MonSnap* o = a.find(m.id);
        if (!o)
        {
            ev.push_back(event(m.egg ? EventType::Egg : m.own ? EventType::Catch : EventType::Gift, m));
            if (down(m))
                ev.push_back(event(EventType::Faint, m));
            continue;
        }
        if (o->egg && !m.egg)
            ev.push_back(event(EventType::Hatch, m));
        else if (!m.egg && o->species != m.species)
        {
            RunEvent e = event(EventType::Evolve, m);
            e.from = o->species;
            ev.push_back(e);
        }
        if (!m.egg && m.level > o->level)
        {
            RunEvent e = event(EventType::Level, m);
            e.from = o->level;
            late.push_back(e);
        }
        if (down(m) && !down(*o))
            ev.push_back(event(EventType::Faint, m));
        else if (down(*o) && !down(m))
            ev.push_back(event(EventType::Heal, m));
        if (o->area != m.area)
        {
            RunEvent e = event(EventType::Move, m);
            e.fromArea = o->area;
            e.fromBox = o->box;
            late.push_back(e);
        }
    }
    for (const MonSnap& o : a.mons)
        if (!b.find(o.id))
            ev.push_back(event(EventType::Gone, o));
    ev.insert(ev.end(), late.begin(), late.end());
    return ev;
}

} // namespace nuzlocke
