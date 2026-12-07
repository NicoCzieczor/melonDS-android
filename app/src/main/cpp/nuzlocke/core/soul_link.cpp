// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
// Port von Hub SaveViewer/soul-link.js – Kommentare dort; hier nur, wo C++ etwas anders machen muss.

#include "nuzlocke/core/soul_link.h"

#include <algorithm>
#include <set>

namespace nuzlocke::soul {

const char* statusName(Status s)
{
    switch (s)
    {
    case Status::Team: return "team";
    case Status::Box: return "box";
    case Status::Daycare: return "daycare";
    case Status::Dead: return "dead";
    case Status::Fainted: return "fainted";
    }
    return "box";
}

const char* reasonName(Reason r)
{
    switch (r)
    {
    case Reason::Extra: return "extra";
    case Reason::NoMatch: return "noMatch";
    case Reason::Traded: return "traded";
    case Reason::NoLocation: return "noLocation";
    case Reason::Blocked: return "blocked";
    case Reason::PartnerGone: return "partnerGone";
    case Reason::Shiny: return "shiny";
    }
    return "noMatch";
}

const char* warningName(Warning::Type t)
{
    switch (t)
    {
    case Warning::Death: return "death";
    case Warning::Team: return "team";
    case Warning::Solo: return "solo";
    }
    return "solo";
}

int encounterLocation(const Entry& e)
{
    return e.eggMet ? e.eggMet : e.met;
}

int dateNum(const Entry& e)
{
    // Hub: m.eggLocation ? (m.eggDate || m.metDate) : (m.metDate || m.eggDate) – Datum fehlt, wenn das Jahr 0 ist
    const Pk4Date* first = e.eggMet ? &e.eggDate : &e.metDate;
    const Pk4Date* second = e.eggMet ? &e.metDate : &e.eggDate;
    const Pk4Date* d = first->year ? first : (second->year ? second : nullptr);
    return d ? d->year * 10000 + d->month * 100 + d->day : 99999999;
}

bool isDead(const Entry& e)
{
    return e.status == Status::Dead || e.status == Status::Fainted;
}

// Hub byEncounterOrder: Datum, dann Fanglevel, dann Reihenfolge auf der Seite (< 0: a zuerst)
static int compareEncounter(const Entry& a, const Entry& b)
{
    if (int d = dateNum(a) - dateNum(b)) return d;
    if (int d = a.metLevel - b.metLevel) return d;
    return a.order - b.order;
}

Result compute(const std::vector<Entry>& A, const std::vector<Entry>& B, const Pins& pins)
{
    Result r;
    std::map<std::string, int> mapB;   // wie Hub: bei gleichem Schlüssel gilt der letzte
    for (size_t i = 0; i < B.size(); i++)
        mapB[B[i].key] = int(i);
    std::set<std::string> pairedA, pairedB;

    // 1. Manuelle Verknüpfungen (müssen in beide Richtungen eingetragen sein)
    for (size_t i = 0; i < A.size(); i++)
    {
        const Entry& a = A[i];
        const auto pin = pins.find(a.key);
        if (pin == pins.end() || pin->second.kind != Pin::Partner)
            continue;
        const std::string& p = pin->second.partner;
        const auto b = mapB.find(p);
        const auto back = pins.find(p);
        if (b == mapB.end() || back == pins.end() || back->second.kind != Pin::Partner || back->second.partner != a.key
            || pairedB.count(p))
            continue;
        r.pairs.push_back({int(i), b->second, true, true, encounterLocation(a)});
        pairedA.insert(a.key);
        pairedB.insert(p);
    }

    auto sortOut = [&](const std::vector<Entry>& list, const std::set<std::string>& paired,
                       std::vector<Unpaired>& unpaired, std::vector<int>& ignored, std::vector<int>& freeOut) {
        for (size_t i = 0; i < list.size(); i++)
        {
            const Entry& e = list[i];
            if (paired.count(e.key))
                continue;
            const auto pin = pins.find(e.key);
            if (pin != pins.end())
            {
                if (pin->second.kind == Pin::Ignored) ignored.push_back(int(i));
                else unpaired.push_back({int(i), pin->second.kind == Pin::Blocked ? Reason::Blocked : Reason::PartnerGone});
                continue;
            }
            if (!e.own) { unpaired.push_back({int(i), Reason::Traded}); continue; }
            if (!encounterLocation(e)) { unpaired.push_back({int(i), Reason::NoLocation}); continue; }
            if (!e.autoLink) { unpaired.push_back({int(i), Reason::Shiny}); continue; }
            freeOut.push_back(int(i));
        }
    };
    std::vector<int> freeA, freeB;
    sortOut(A, pairedA, r.unpairedA, r.ignoredA, freeA);
    sortOut(B, pairedB, r.unpairedB, r.ignoredB, freeB);

    // 2. Automatisch nach Begegnungsort. std::map läuft aufsteigend – wie die Zahl-Schlüssel eines JS-Objekts im Hub.
    auto group = [](const std::vector<Entry>& list, const std::vector<int>& idx) {
        std::map<int, std::vector<int>> g;
        for (int i : idx)
            g[encounterLocation(list[size_t(i)])].push_back(i);
        for (auto& kv : g)
            std::stable_sort(kv.second.begin(), kv.second.end(),
                             [&](int x, int y) { return compareEncounter(list[size_t(x)], list[size_t(y)]) < 0; });
        return g;
    };
    const auto gA = group(A, freeA), gB = group(B, freeB);
    std::set<int> locs;
    for (const auto& kv : gA) locs.insert(kv.first);
    for (const auto& kv : gB) locs.insert(kv.first);
    static const std::vector<int> none;
    for (int k : locs)
    {
        const auto ia = gA.find(k), ib = gB.find(k);
        const std::vector<int>& la = ia != gA.end() ? ia->second : none;
        const std::vector<int>& lb = ib != gB.end() ? ib->second : none;
        const size_t n = std::min(la.size(), lb.size());
        const bool sure = la.size() == 1 && lb.size() == 1;
        for (size_t i = 0; i < n; i++)
            r.pairs.push_back({la[i], lb[i], false, sure, k});
        for (size_t j = n; j < la.size(); j++)
            r.unpairedA.push_back({la[j], lb.empty() ? Reason::NoMatch : Reason::Extra});
        for (size_t j = n; j < lb.size(); j++)
            r.unpairedB.push_back({lb[j], la.empty() ? Reason::NoMatch : Reason::Extra});
    }

    // Reihenfolge: grob nach Spielverlauf (frühestes Datum, dann Ort). Hub-sort ist stabil → stable_sort.
    auto pairDate = [&](const Pair& p) { return std::min(dateNum(A[size_t(p.a)]), dateNum(B[size_t(p.b)])); };
    std::stable_sort(r.pairs.begin(), r.pairs.end(), [&](const Pair& p, const Pair& q) {
        const int d = pairDate(p) - pairDate(q);
        return d ? d < 0 : p.loc < q.loc;
    });
    auto sortUnpaired = [](std::vector<Unpaired>& list, const std::vector<Entry>& side) {
        std::stable_sort(list.begin(), list.end(), [&](const Unpaired& u, const Unpaired& v) {
            const Entry& eu = side[size_t(u.e)];
            const Entry& ev = side[size_t(v.e)];
            const int c = compareEncounter(eu, ev);
            return c ? c < 0 : encounterLocation(eu) < encounterLocation(ev);
        });
    };
    sortUnpaired(r.unpairedA, A);
    sortUnpaired(r.unpairedB, B);

    // 4. Regelverstöße (3. – Festlegungen – gibt es hier nicht)
    for (size_t i = 0; i < r.pairs.size(); i++)
    {
        const Entry& a = A[size_t(r.pairs[i].a)];
        const Entry& b = B[size_t(r.pairs[i].b)];
        const bool da = isDead(a), db = isDead(b);
        if (da != db)
            r.warnings.push_back({Warning::Death, int(i), da, -1});
        else if (!da && (a.status == Status::Team) != (b.status == Status::Team))
            r.warnings.push_back({Warning::Team, int(i), a.status == Status::Team, -1});
    }
    for (const Unpaired& u : r.unpairedA)
        if (A[size_t(u.e)].status == Status::Team)
            r.warnings.push_back({Warning::Solo, -1, true, u.e});
    for (const Unpaired& u : r.unpairedB)
        if (B[size_t(u.e)].status == Status::Team)
            r.warnings.push_back({Warning::Solo, -1, false, u.e});
    std::stable_sort(r.warnings.begin(), r.warnings.end(),
                     [](const Warning& x, const Warning& y) { return int(x.type) < int(y.type); });
    return r;
}

std::string pairId(const std::string& a, const std::string& b)
{
    return a < b ? a + "|" + b : b + "|" + a;
}

std::string partnerOf(const Result& r, const std::vector<Entry>& A, const std::vector<Entry>& B, const std::string& key)
{
    for (const Pair& p : r.pairs)
    {
        if (A[size_t(p.a)].key == key) return B[size_t(p.b)].key;
        if (B[size_t(p.b)].key == key) return A[size_t(p.a)].key;
    }
    return {};
}

static Pin partner(const std::string& key) { return {Pin::Partner, key}; }
static Pin blocked() { return {Pin::Blocked, {}}; }

Pins link(const Pins& pins, const Result& r, const std::vector<Entry>& A, const std::vector<Entry>& B,
          const std::string& a, const std::string& b)
{
    Pins out = pins;
    for (const std::string* k : {&a, &b})
    {
        const std::string old = partnerOf(r, A, B, *k);
        if (!old.empty() && old != a && old != b)
            out[old] = blocked();
    }
    out[a] = partner(b);
    out[b] = partner(a);
    return out;
}

Pins unlink(const Pins& pins, const std::string& a, const std::string& b)
{
    Pins out = pins;
    out[a] = blocked();
    out[b] = blocked();
    return out;
}

Pins confirm(const Pins& pins, const std::string& a, const std::string& b)
{
    Pins out = pins;
    out[a] = partner(b);
    out[b] = partner(a);
    return out;
}

Pins ignore(const Pins& pins, const Result& r, const std::vector<Entry>& A, const std::vector<Entry>& B,
            const std::string& key)
{
    Pins out = pins;
    const std::string old = partnerOf(r, A, B, key);
    if (!old.empty())
        out[old] = blocked();
    out[key] = {Pin::Ignored, {}};
    return out;
}

Pins restore(const Pins& pins, const std::string& key)
{
    Pins out = pins;
    out.erase(key);
    return out;
}

} // namespace nuzlocke::soul
