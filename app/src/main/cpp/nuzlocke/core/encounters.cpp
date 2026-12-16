// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
// Begegnungen – siehe encounters.h.

#include "nuzlocke/core/encounters.h"

#include "nuzlocke/core/game_data.h"
#include "nuzlocke/core/pk4.h"

namespace nuzlocke {

std::string encounterKind(const LiveBattle& b)
{
    using namespace battle;
    if (b.type & (TRAINER | LINK | FRONTIER | PAL_PARK | CATCH_TUTORIAL))
        return "";
    if (b.type & ROAMER)
        return "roamer";
    if (b.type & DOUBLES)
        return b.enemies.size() > 2 ? "horde" : "double";   // zwei Wilde, Horde (ORAS) oder mit Begleiter – zählt nicht (10.1)
    if (b.status & STATUS_HONEY_TREE)
        return "honey";
    if (b.status & (STATUS_LEGENDARY | STATUS_GIRATINA))
        return "static";   // alle Statics außer Rotom und Kryppuk haben das Bit (CLAUDE.md 8.3)
    if (b.type & SAFARI)
        return "safari";
    return "wild";
}

std::optional<RunEncounter> encounterFromBattle(const GameData& d, const LiveBattle& b, int64_t nowMs)
{
    const std::string kind = encounterKind(b);
    if (kind.empty())
        return std::nullopt;
    RunEncounter e;
    e.ms = nowMs;
    e.map = b.map;
    // Ortsname: aus der Karte (Daten), sonst der, den das Spiel in den Kampf geschrieben hat
    const MapInfo* m = d.map(b.map);
    e.loc = m && m->loc ? m->loc : b.label;
    e.kind = kind;
    e.result = battle::resultName(b.result);
    for (const auto& raw : b.enemies)
        if (auto p = readPokemon(d, raw.data(), partyMonSize(d)))
            e.foes.push_back({p->key(), p->species, p->form, p->level, p->shiny});
    if (e.foes.empty())
        return std::nullopt;
    return e;
}

std::string describeBattle(const GameData& d, const LiveBattle& b)
{
    const std::string kind = encounterKind(b);
    std::string text = kind.empty() ? "Trainerkampf" : kind == "horde" ? "Horde" : kind == "double" ? "Doppelkampf (wild)"
                     : kind == "static" ? "Static-Kampf" : kind == "honey" ? "Honigbaum-Kampf"
                     : kind == "roamer" ? "Wanderndes Pokémon" : "Wildkampf";
    std::string foes;
    for (const auto& raw : b.enemies)
        if (auto p = readPokemon(d, raw.data(), partyMonSize(d)))
        {
            const std::string name = p->species > 0 && p->species <= d.speciesCount() ? d.species[size_t(p->species)].de : "?";
            foes += (foes.empty() ? "" : ", ") + name + (p->shiny ? " ✦" : "") + " (Lv " + std::to_string(p->level) + ")";
        }
    text += ": " + (foes.empty() ? std::string("?") : foes);
    if (const NamePair* at = d.mapLocation(b.map))
        text += " auf " + at->de;
    else if (const NamePair* loc = b.label > 0 ? d.metLocation(b.label) : nullptr)   // ORAS: Ort aus dem Kampf
        text += " auf " + loc->de;
    if (b.ended)
    {
        static const char* const names[] = {"Ende unbekannt", "gewonnen", "verloren", "unentschieden", "gefangen",
                                             "geflohen", "Gegner geflohen"};
        text += std::string(" – ") + (b.result >= 0 && b.result <= 6 ? names[b.result] : "?");
    }
    return text;
}

} // namespace nuzlocke

// ── Regeln ──────────────────────────────────────────────────────────────────────────────────────────────────────

#include <algorithm>
#include <functional>
#include <numeric>
#include <limits>
#include <set>

namespace nuzlocke {

namespace {
constexpr int EEVEE = 133;

uint32_t fnv(const std::string& s)
{
    uint32_t h = 2166136261u;
    for (unsigned char c : s)
        h = (h ^ c) * 16777619u;
    return h;
}

std::string speciesName(const GameData& d, int s)
{
    return s > 0 && s <= d.speciesCount() ? d.species[size_t(s)].de : "#" + std::to_string(s);
}
} // namespace

bool Family::isEnd(int species) const
{
    return std::find(ends.begin(), ends.end(), species) != ends.end();
}

Families::Families(const GameData& d)
{
    const int n = d.speciesCount();
    index.assign(size_t(n) + 1, -1);
    std::vector<int> parent(size_t(n) + 1);
    std::iota(parent.begin(), parent.end(), 0);
    std::function<int(int)> find = [&](int x) { return parent[size_t(x)] == x ? x : parent[size_t(x)] = find(parent[size_t(x)]); };
    for (int s = 1; s <= n; s++)
        for (const Evolution& e : d.species[size_t(s)].evolutions)
            if (e.to >= 1 && e.to <= n)
                parent[size_t(find(s))] = find(e.to);
    std::map<int, size_t> byRoot;
    for (int s = 1; s <= n; s++)
    {
        const int r = find(s);
        auto it = byRoot.find(r);
        if (it == byRoot.end())
        {
            it = byRoot.emplace(r, list.size()).first;
            list.emplace_back();
        }
        Family& f = list[it->second];
        f.members.push_back(s);
        index[size_t(s)] = int(it->second);
    }
    for (Family& f : list)
    {
        for (int s : f.members)
        {
            bool evolves = false;
            for (const Evolution& e : d.species[size_t(s)].evolutions)
                evolves = evolves || (e.to >= 1 && e.to <= n);
            if (!evolves)
                f.ends.push_back(s);
        }
        f.branched = f.ends.size() > 1;
        f.eevee = std::find(f.members.begin(), f.members.end(), EEVEE) != f.members.end();
    }
}

const Family* Families::of(int species) const
{
    return species >= 0 && species < int(index.size()) && index[size_t(species)] >= 0 ? &list[size_t(index[size_t(species)])] : nullptr;
}

EncounterEval evaluateEncounters(const GameData& d, const RunState& run)
{
    const Families fams(d);
    EncounterEval ev;
    ev.routes.resize(d.routes.size());
    for (size_t i = 0; i < ev.routes.size(); i++)
        ev.routes[i].route = int(i);

    // Wo tauchte ein Pokémon zuerst auf (Gegner einer Begegnung)? – für „beim Erhalten frei“
    std::map<std::string, std::pair<const RunEncounter*, const RunEncounter::Foe*>> seen;
    for (const RunEncounter& e : run.encounters)
        for (const RunEncounter::Foe& f : e.foes)
            seen.emplace(f.id, std::make_pair(&e, &f));
    // Gefangen als zählende Erstbegegnung (auch ein Shiny) – füllt die Schleife unten in Zeitreihenfolge
    std::set<std::string> counted;
    auto exempt = [&](const RunMon& m) {
        if (m.origin == MonOrigin::Gift || m.origin == MonOrigin::Egg)
            return true;
        auto it = seen.find(m.id);
        if (it == seen.end())
            return false;
        const std::string& k = it->second.first->kind;
        // Shiny außerhalb der Erstbegegnung („darf man immer fangen“) sperrt beim Erhalten nichts; als Erstbegegnung
        // gefangen ist es ein normaler Fang (Nico, 10.12.2026: „Pech und Glück zugleich“)
        return k == "static" || k == "honey" || k == "roamer" || (it->second.second->shiny && !counted.count(m.id));
    };
    const long long BEFORE = -1;   // Grundstand
    auto gotAt = [&](const RunMon& m) { return m.origin == MonOrigin::Baseline ? BEFORE : m.firstSeenPlayTime; };
    // Eigenes Pokémon zählt als Dupe zur Zeit t: schon da, nicht beim Erhalten frei, nicht vorher gestorben,
    // nicht verschwunden (freigelassen = kam nicht zustande, CLAUDE.md 10 „Verschwunden ≠ Verlust“)
    // selfId: das Pokémon, um dessen eigene Begegnung es gerade geht – es ist nie sein eigener Dupe. (S2/W2: der Fang
    // steht schon im Spielstand, bevor der Kampf als beendet gilt – mit einer Sekunde Spielzeit dazwischen sah die
    // Erstbegegnung sonst ihr eigenes Pokémon als Dupe, Begegnungen Phase 3.)
    std::string selfId;
    auto ownedAt = [&](const RunMon& m, long long t) {
        return gotAt(m) <= t && m.fate != MonFate::Gone && !(m.fate == MonFate::Dead && m.deathPlayTime <= t) && !exempt(m)
               && m.id != selfId;
    };
    auto monName = [&](const RunMon& m) { return m.nick.empty() ? speciesName(d, m.species) : m.nick; };

    struct FamState
    {
        std::string allGone;                    // ganze Familie weg (Grund)
        int allGoneRep = 0;                     // … wegen dieser Art (verpasst / gestorben als)
        std::string allGoneBy;                  // … wegen dieses Pokémon (eigenes oder Gegner einer Begegnung)
        std::string stemGone;                   // verzweigt: Stamm + Zwischenstufen weg (Grund)
        int stemGoneRep = 0;
        std::string stemGoneBy;
        std::set<int> endsTaken;                // verzweigt nach stemGone: genommene Endstufen
        std::map<int, std::string> endsTakenBy; // … von diesem Pokémon (das erste)
        std::map<int, std::string> endGone;     // Evoli: einzelne Entwicklungen weg (Grund)
        std::map<int, std::string> endGoneBy;
    };
    std::map<const Family*, FamState> st;

    // Gesperrt zur Zeit t? "" = frei. rep (darf nullptr sein) = Vertreter der Sperre (BlockGroup), by (darf nullptr sein)
    // = Schlüssel des Pokémon, das die Sperre auslöst ("" = keins, z. B. „Alle Entwicklungen benutzt“)
    std::function<std::string(int, long long, int*, std::string*)> blockedRep = [&](int s, long long t, int* rep, std::string* by) -> std::string {
        int dummy = 0;
        int& r = rep ? *rep : dummy;
        std::string dummyBy;
        std::string& b = by ? *by : dummyBy;
        const Family* f = fams.of(s);
        if (!f)
            return "";
        FamState& fs = st[f];
        if (!fs.allGone.empty())
        {
            r = fs.allGoneRep;
            b = fs.allGoneBy;
            return fs.allGone;
        }
        if (f->eevee)
        {
            if (s != EEVEE)
            {
                r = s;
                if (auto it = fs.endGone.find(s); it != fs.endGone.end())
                {
                    b = fs.endGoneBy[s];
                    return it->second;
                }
                for (const auto& [id, m] : run.mons)
                    if (m.species == s && ownedAt(m, t))
                    {
                        b = m.id;
                        return "Dupe: " + monName(m);
                    }
                return "";
            }
            for (int e : f->ends)
                if (blockedRep(e, t, nullptr, nullptr).empty())
                    return "";
            r = EEVEE;
            return "Alle Entwicklungen benutzt";
        }
        // Verzweigt, Stamm weg: Stamm + Zwischenstufen gesperrt, von den Endstufen (Anzahl − 1) frei, wer zuerst kommt
        // (Rabauz: zwei von drei) – hier gilt nicht „ein lebendes Mitglied sperrt alles“
        if (f->branched && !fs.stemGone.empty())
        {
            if (!f->isEnd(s))
            {
                r = fs.stemGoneRep;
                b = fs.stemGoneBy;
                return fs.stemGone;
            }
            // Genommene Endstufe und die dadurch gesperrten anderen: eine Sperre (gleicher Grund, gleicher Vertreter)
            if (fs.endsTaken.count(s) || fs.endsTaken.size() + 1 >= f->ends.size())
            {
                r = fs.endsTaken.count(s) ? s : *fs.endsTaken.begin();
                if (fs.endsTaken.size() + 1 >= f->ends.size())
                    r = *fs.endsTaken.begin();
                b = fs.endsTakenBy[r];
                return "Endstufe genommen: " + speciesName(d, r);
            }
            return "";
        }
        for (const auto& [id, m] : run.mons)
            if (fams.of(m.species) == f && ownedAt(m, t))
            {
                r = m.species;   // die Art, die das eigene Pokémon gerade hat
                b = m.id;
                return "Dupe: " + monName(m);
            }
        return "";
    };
    auto blockedAt = [&](int s, long long t) { return blockedRep(s, t, nullptr, nullptr); };
    // Evoli tot/verpasst → Glücksrad unter den offenen Entwicklungen (fest aus dem Schlüssel)
    auto spinWheel = [&](const Family* f, const std::string& key, const std::string& why, long long t) {
        std::vector<int> open;
        for (int e : f->ends)
            if (blockedAt(e, t).empty())
                open.push_back(e);
        if (open.empty())
            return;
        const int pick = open[fnv(key) % open.size()];
        st[f].endGone[pick] = "Glücksrad (" + why + ")";
        st[f].endGoneBy[pick] = key;
        ev.wheel[pick] = why;
    };
    // Familie wegen Tod oder verpasster Erstbegegnung sperren
    auto lose = [&](int s, const std::string& key, const std::string& why, long long t) {
        const Family* f = fams.of(s);
        if (!f)
            return;
        FamState& fs = st[f];
        if (f->eevee)
        {
            if (s == EEVEE)
                spinWheel(f, key, why, t);
            else if (!fs.endGone.count(s))
            {
                fs.endGone[s] = why;
                fs.endGoneBy[s] = key;
            }
        }
        else if (f->branched && !f->isEnd(s))
        {
            if (fs.stemGone.empty())
            {
                fs.stemGone = why;
                fs.stemGoneRep = s;
                fs.stemGoneBy = key;
            }
        }
        else if (fs.allGone.empty())
        {
            fs.allGone = why;
            fs.allGoneRep = s;
            fs.allGoneBy = key;
        }
    };

    // Alles in Spielzeit-Reihenfolge; bei gleicher Zeit: Grundstand, Begegnung, Fang, Tod
    struct Step { long long t; int order; int enc; const RunMon* mon; };
    std::vector<Step> steps;
    for (size_t i = 0; i < run.encounters.size(); i++)
        steps.push_back({run.encounters[i].playTime, 1, int(i), nullptr});
    for (const auto& [id, m] : run.mons)
    {
        steps.push_back({gotAt(m), m.origin == MonOrigin::Baseline ? 0 : 2, -1, &m});
        if (m.fate == MonFate::Dead)
            steps.push_back({m.deathPlayTime, 3, -1, &m});
    }
    std::stable_sort(steps.begin(), steps.end(), [](const Step& a, const Step& b) {
        return a.t != b.t ? a.t < b.t : a.order < b.order;
    });

    // Orte, an denen ein eigenes Pokémon gefangen wurde, ohne dass die App die Begegnung gesehen hat: Fangort zählt.
    // baselineOnly: nur der Grundstand (vor der App) – das gilt VOR allen erfassten Begegnungen (Nicos Testspiel:
    // Route 201 längst erledigt, ein neuer Wildkampf dort zählt nicht mehr). Danach (nach den Begegnungen) auch
    // Fänge, deren Kampf die App verpasst hat.
    auto fillFromMet = [&](bool baselineOnly) {
        for (RouteResult& rr : ev.routes)
        {
            if (rr.state != RouteResult::Open)
                continue;
            const RunMon* best = nullptr;
            for (const auto& [id, m] : run.mons)
            {
                const int loc = m.eggMet ? 0 : m.met;   // Eier zählen nicht als Begegnung
                const auto& locs = d.routes[size_t(rr.route)].locs;
                if ((baselineOnly && m.origin != MonOrigin::Baseline) || m.origin == MonOrigin::Gift || m.origin == MonOrigin::Egg
                    || m.origin == MonOrigin::Starter || exempt(m) || std::find(locs.begin(), locs.end(), loc) == locs.end())
                    continue;
                if (!best || gotAt(m) < gotAt(*best) || (gotAt(m) == gotAt(*best) && m.id < best->id))
                    best = &m;
            }
            if (best)
            {
                rr.state = RouteResult::Caught;
                rr.monId = best->id;
            }
        }
    };
    fillFromMet(true);
    for (const Step& sp : steps)
    {
        if (sp.order == 3)
        {
            const RunMon& m = *sp.mon;
            lose(m.deathSpecies > 0 ? m.deathSpecies : m.species, m.id, "Tod: " + monName(m), sp.t);
            continue;
        }
        if (sp.order == 0 || sp.order == 2)
        {
            // Erhalten: verzweigte Familie nach dem Verlust des Stamms → eine Endstufe ist genommen
            const RunMon& m = *sp.mon;
            const Family* f = fams.of(m.species);
            if (f && f->branched && !f->eevee && f->isEnd(m.species) && !exempt(m) && !st[f].stemGone.empty()
                && st[f].endsTaken.insert(m.species).second)
                st[f].endsTakenBy[m.species] = m.id;
            continue;
        }
        const RunEncounter& e = run.encounters[size_t(sp.enc)];
        const int r = d.routeOfLoc(e.loc);
        if (r < 0 || e.foes.empty())
            continue;
        RouteResult& rr = ev.routes[size_t(r)];
        if (rr.encounter >= 0 || rr.state != RouteResult::Open)
        {
            rr.later++;
            continue;
        }
        std::string why;
        if (e.kind == "horde") why = "Horde";
        else if (e.kind == "double") why = "Doppelkampf";
        else if (e.kind == "static") why = "Static";
        else if (e.kind == "honey") why = "Honigbaum";
        else if (e.kind == "roamer") why = "Wanderndes Pokémon";
        // Shiny als erste Begegnung zählt (auch aus gesperrter Familie – Shinys darf man immer fangen)
        else if (!e.foes[0].shiny)
        {
            selfId = e.foes[0].id;
            if (const std::string b = blockedAt(e.foes[0].species, sp.t); !b.empty())
                why = "Gesperrt – " + b;
            selfId.clear();
        }
        if (!why.empty())
        {
            rr.skipped.push_back({sp.enc, why});
            continue;
        }
        rr.encounter = sp.enc;
        const RunEncounter::Foe& foe = e.foes[0];
        if (e.result == "captured" || run.mons.count(foe.id))
        {
            rr.state = RouteResult::Caught;
            rr.monId = foe.id;
            counted.insert(foe.id);
        }
        else
        {
            rr.state = RouteResult::Missed;
            lose(foe.species, foe.id, "Verpasst auf " + d.routes[size_t(r)].name, sp.t);
        }
    }

    fillFromMet(false);

    const long long END = std::numeric_limits<long long>::max();
    std::map<std::pair<int, std::string>, BlockGroup> byRep;
    for (int s = 1; s <= d.speciesCount(); s++)
    {
        int r = 0;
        std::string by;
        std::string b = blockedRep(s, END, &r, &by);
        if (b.empty())
            continue;
        if (!by.empty())
            ev.blockedBy[s] = by;
        BlockGroup& g = byRep[{r ? r : s, b}];
        g.rep = r ? r : s;
        g.why = b;
        g.covers.push_back(s);
        ev.blocked[s] = std::move(b);
    }
    static const std::vector<std::string> kindOrder = {"missed", "dead", "wheel", "dupe"};
    auto rank = [](const BlockGroup& g) {
        return int(std::find(kindOrder.begin(), kindOrder.end(), blockKind(g.why)) - kindOrder.begin());
    };
    for (auto& [k, g] : byRep)
        ev.groups.push_back(std::move(g));
    std::stable_sort(ev.groups.begin(), ev.groups.end(), [&](const BlockGroup& a, const BlockGroup& b) {
        return rank(a) != rank(b) ? rank(a) < rank(b) : a.rep < b.rep;
    });
    return ev;
}

WrongEvolution wrongEvolution(const GameData& d, const RunState& run, const std::string& id, int from, int to)
{
    // Nur was die Auswertung braucht (Pokémon + Begegnungen), ohne das Pokémon selbst
    RunState others;
    others.mons = run.mons;
    others.mons.erase(id);
    others.encounters = run.encounters;
    const EncounterEval ev = evaluateEncounters(d, others);
    const auto target = ev.blocked.find(to);
    if (target == ev.blocked.end())
        return {};
    const auto before = ev.blocked.find(from);
    if (before != ev.blocked.end() && before->second == target->second)
        return {};

    WrongEvolution out;
    out.why = target->second;
    const auto byIt = ev.blockedBy.find(to);
    const std::string by = byIt == ev.blockedBy.end() ? std::string() : byIt->second;
    auto place = [&](int loc) { const NamePair* n = d.metLocation(loc); return n ? n->de : std::string(); };
    // Eigenes Pokémon: „Kapoera „KICKY“ (gefangen auf Route 207)“ – Art beim Tod, sonst die jetzige
    auto own = [&](const RunMon& m, bool dead) {
        std::string t = speciesName(d, dead && m.deathSpecies > 0 ? m.deathSpecies : m.species);
        if (!m.nick.empty())
            t += " „" + m.nick + "“";
        std::string where;
        if (m.origin == MonOrigin::Starter) where = "dein Starter";
        else if (m.origin == MonOrigin::Egg || m.eggMet) where = "aus einem Ei";
        else if (m.origin == MonOrigin::Gift) where = m.met ? "erhalten in " + place(m.met) : "Geschenk";
        else if (m.met) where = "gefangen auf " + place(m.met);
        return where.empty() ? t : t + " (" + where + ")";
    };
    // Gegner einer Begegnung (verpasste Erstbegegnung): „Erstbegegnung Evoli auf Route 208 verpasst“
    auto missed = [&](const std::string& key) -> std::string {
        for (const RunEncounter& e : run.encounters)
            for (const RunEncounter::Foe& f : e.foes)
                if (f.id == key)
                {
                    const std::string at = place(e.loc);
                    return "Erstbegegnung " + speciesName(d, f.species) + (at.empty() ? "" : " auf " + at) + " verpasst";
                }
        return "";
    };
    // Grund in Worten; inner = Grund ohne „Glücksrad (…)“
    auto explain = [&](const std::string& why) -> std::string {
        const auto m = others.mons.find(by);
        const bool isOwn = m != others.mons.end();
        if (why.rfind("Endstufe genommen", 0) == 0)
            return isOwn ? "Endstufe schon genommen: " + own(m->second, false) + "." : why + ".";
        if (why.rfind("Dupe", 0) == 0)
            return isOwn ? "Dupe – du hast schon " + own(m->second, false) + "." : why + ".";
        if (why.rfind("Tod", 0) == 0)
            return isOwn ? "Gesperrt, weil " + own(m->second, true) + " gestorben ist." : why + ".";
        if (why.rfind("Verpasst", 0) == 0)
        {
            const std::string t = missed(by);
            return t.empty() ? why + "." : "Gesperrt: " + t + ".";
        }
        if (why.rfind("Glücksrad", 0) == 0)
        {
            // „Glücksrad (Tod: Evoli)“ / „Glücksrad (Verpasst auf Route 208)“
            std::string after;
            if (isOwn) after = own(m->second, true) + " ist gestorben";
            else after = missed(by);
            return "Vom Glücksrad gesperrt" + (after.empty() ? " (" + why + ")" : " – " + after) + ".";
        }
        return why + ".";
    };
    out.text = speciesName(d, from) + " hat sich zu " + speciesName(d, to) + " entwickelt – " + speciesName(d, to)
             + " war schon gesperrt. " + explain(out.why);
    return out;
}

std::string blockKind(const std::string& why)
{
    std::string w = why;
    if (w.rfind("bei ", 0) == 0)
        if (const size_t colon = w.find(": "); colon != std::string::npos)
            w = w.substr(colon + 2);
    if (w.rfind("Verpasst", 0) == 0) return "missed";
    if (w.rfind("Tod", 0) == 0) return "dead";
    if (w.rfind("Glücksrad", 0) == 0) return "wheel";
    return "dupe";
}

BattleVerdict judgeBattle(const GameData& d, const EncounterEval& ev, const LiveBattle& b)
{
    BattleVerdict v;
    const std::string kind = encounterKind(b);
    if (kind.empty())
        return v;   // Trainer usw.
    const MapInfo* m = d.map(b.map);
    const int loc = m && m->loc ? m->loc : b.label;
    v.route = d.routeOfLoc(loc);
    const std::string where = v.route >= 0 ? d.routes[size_t(v.route)].name : std::string();
    std::vector<Pokemon> foes;
    for (const auto& raw : b.enemies)
        if (auto p = readPokemon(d, raw.data(), partyMonSize(d)))
            foes.push_back(*p);
    if (v.route < 0)
    {
        v.kind = BattleVerdict::NoRoute;
        v.text = "Kein Ort für Erstbegegnungen";
        return v;
    }
    const RouteResult& rr = ev.routes[size_t(v.route)];
    const bool shiny = std::any_of(foes.begin(), foes.end(), [](const Pokemon& p) { return p.shiny; });
    if (rr.state != RouteResult::Open && shiny)
    {
        v.kind = BattleVerdict::Shiny;
        v.text = "Shiny – darfst du trotzdem fangen";
        return v;
    }
    if (rr.state != RouteResult::Open)
    {
        v.kind = BattleVerdict::RouteDone;
        v.text = where + " schon erledigt";
        return v;
    }
    if (kind == "horde") { v.kind = BattleVerdict::Double; v.text = "Horde – zählt nicht"; return v; }
    if (kind == "double") { v.kind = BattleVerdict::Double; v.text = "Doppelkampf – zählt nicht"; return v; }
    if (kind != "wild" && kind != "safari") { v.kind = BattleVerdict::Exempt; v.text = "Static – frei"; return v; }
    if (shiny)
    {
        v.kind = BattleVerdict::Counts;
        v.text = "Erstbegegnung " + where + " – zählt (Shiny ✦)";
        return v;
    }
    if (!foes.empty())
        if (auto it = ev.blocked.find(foes[0].species); it != ev.blocked.end())
        {
            v.kind = BattleVerdict::Blocked;
            v.text = speciesName(d, foes[0].species) + " gesperrt (" + it->second + ") – nächste zählt";
            return v;
        }
    v.kind = BattleVerdict::Counts;
    v.text = "Erstbegegnung " + where + " – zählt";
    return v;
}

} // namespace nuzlocke
