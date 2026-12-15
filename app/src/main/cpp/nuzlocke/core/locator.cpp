// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/locator.h"
#include "nuzlocke/core/game_module.h"
#include "nuzlocke/core/log.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iterator>
#include <string>

namespace nuzlocke {

namespace {

inline uint32_t u16(const uint8_t* b, size_t o) { return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8); }
inline uint32_t u32(const uint8_t* b, size_t o)
{
    return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8) | (uint32_t(b[o + 2]) << 16) | (uint32_t(b[o + 3]) << 24);
}

std::string hex32(uint32_t v)
{
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%08X", unsigned(v));
    return buf;
}

std::string timeText(const PlayTime& t)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "%d:%02d:%02d", t.hours, t.minutes, t.seconds);
    return buf;
}

std::string seconds(int reads)   // Lesevorgänge → ungefähre Sekunden (4 pro Sekunde)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f s", reads / 4.0);
    return buf;
}

} // namespace

uint64_t fingerprint(const uint8_t* p, size_t n, uint64_t h)
{
    for (size_t i = 0; i < n; i++)
    {
        h ^= p[i];
        h *= 0x100000001B3ull;
    }
    return h;
}

uint64_t monKey(const uint8_t* d)
{
    return (uint64_t(u32(d, 0)) << 32) | (uint64_t(u16(d, 0x0C)) << 16) | u16(d, 0x0E);
}

uint64_t monKey6(const uint8_t* d)
{
    return (uint64_t(u32(d, 0x18)) << 32) | (uint64_t(u16(d, 0x0C)) << 16) | u16(d, 0x0E);
}

bool PartyCopy::allValid() const
{
    for (int i = 0; i < count; i++)
        if (!mons[i].valid)
            return false;
    return count > 0;
}

uint64_t SaveRegions::combined() const
{
    uint64_t h = FINGERPRINT_START;
    for (const Part& p : parts)
    {
        const uint64_t v[3] = {uint64_t(p.kind), uint64_t(p.index), p.hash};
        h = fingerprint(reinterpret_cast<const uint8_t*>(v), sizeof v, h);
    }
    return h;
}

std::string describeChanges(const SaveRegions& a, const SaveRegions& b)
{
    if (a.parts.size() != b.parts.size())
        return "Aufbau geändert";
    std::string out;
    auto add = [&](const std::string& s) { out += (out.empty() ? "" : ", ") + s; };
    for (size_t i = 0; i < b.parts.size(); i++)
    {
        const SaveRegions::Part& p = b.parts[i];
        if (a.parts[i] == p)
            continue;
        const std::string nr = std::to_string(p.index + 1);
        switch (p.kind)
        {
        case SaveRegions::Trainer: add("Trainer"); break;
        case SaveRegions::PartyHead: add("Team-Anzahl"); break;
        case SaveRegions::Party: add("Team-Platz " + nr); break;
        case SaveRegions::Daycare: add("Pension"); break;
        case SaveRegions::Box: add("Box " + nr); break;
        case SaveRegions::StorageRest: add("Boxnamen/aktuelle Box"); break;
        case SaveRegions::Watched: add("Story-Marker/Ort"); break;
        }
    }
    return out.empty() ? "nichts" : out;
}

void Locator::noteProblem(bool noCopy, const std::string& detail)
{
    problem = (noCopy ? "keine gültige Kopie: " : "Inhalt geändert: ") + detail;
    if (!published)
        return;   // noch nie einen Stand gehabt → keine Störung, sondern Suche
    unstable++;
    (noCopy ? noCopyReads : changedReads)++;
    if (reasons.size() < 30 || reasons.count(problem))
        reasons[problem]++;
    if (unstable == 8)
        Log::write("Kein neuer Stand seit " + seconds(unstable) + " – " + problem);
    else if (unstable > 8 && unstable % 20 == 8)
        Log::write("Immer noch kein neuer Stand (seit " + seconds(unstable) + "): " + problemSummary());
}

void Locator::endProblem()
{
    if (unstable >= 8)
        Log::write("Wieder stabil nach " + seconds(unstable) + " – " + problemSummary());
    unstable = noCopyReads = changedReads = 0;
    reasons.clear();
    problem.clear();
}

std::string Locator::problemSummary() const
{
    std::vector<std::pair<int, std::string>> top;
    for (const auto& [text, n] : reasons)
        top.emplace_back(n, text);
    std::sort(top.begin(), top.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string out = std::to_string(noCopyReads) + "× keine gültige Kopie, " + std::to_string(changedReads)
                      + "× Inhalt geändert";
    for (size_t i = 0; i < top.size() && i < 3; i++)
        out += " | " + std::to_string(top[i].first) + "× " + top[i].second;
    return out;
}

void Locator::mergeParty(const std::vector<PartyCopy>& parties, size_t saveHeader, std::vector<uint8_t>& general,
                         std::array<bool, 6>& fromBattle, uint64_t tick)
{
    const PartyCopy* save = nullptr;
    for (const PartyCopy& p : parties)
        if (p.offset == saveHeader)
            save = &p;
    if (!save)
        return;
    std::array<uint64_t, 6> keys{};
    for (int i = 0; i < save->count; i++)
        keys[i] = save->mons[i].key;
    auto inTeam = [&](uint64_t k) { return std::find(keys.begin(), keys.begin() + save->count, k) != keys.begin() + save->count; };

    // Jede gültige Kopie eines Team-Pokémon in irgendeiner Team-Struktur beobachten. Neu gesehen gilt nur der
    // Spielstand sofort; eine Kopie (Kampf) erst, wenn sie sich ändert – liegengebliebene Kopien gewinnen so nie.
    for (const PartyCopy& p : parties)
        for (int i = 0; i < p.count; i++)
        {
            const PartyCopy::Mon& m = p.mons[i];
            if (!m.valid || !inTeam(m.key))
                continue;
            const uint64_t h = fingerprint(m.dec.data(), game->partyMonSize());
            MonTrack& t = monTracks[{p.offset, m.key}];
            if (t.seen == 0)
                t.changed = p.offset == saveHeader ? tick : 0;
            else if (t.hash != h)
                t.changed = tick;
            t.hash = h;
            t.seen = tick;
            t.dec = m.dec;
        }
    for (auto it = monTracks.begin(); it != monTracks.end();)
        it = tick - it->second.seen > 40 ? monTracks.erase(it) : std::next(it);

    // Je Team-Platz die zuletzt geänderte Kopie; Gleichstand → Spielstand. Sauber verschlüsselt einsetzen.
    for (int i = 0; i < save->count; i++)
    {
        const MonTrack* best = nullptr;
        size_t bestCopy = 0;
        for (const auto& [id, t] : monTracks)
        {
            if (id.second != keys[i])
                continue;
            if (!best || t.changed > best->changed || (t.changed == best->changed && id.first == saveHeader))
            {
                best = &t;
                bestCopy = id.first;
            }
        }
        if (!best)
            continue;
        // „aus dem Kampf“ nur, wenn der Inhalt sich wirklich vom Spielstand unterscheidet (Schaden, Trank …)
        auto saveTrack = monTracks.find({saveHeader, keys[i]});
        fromBattle[i] = bestCopy != saveHeader && (saveTrack == monTracks.end() || saveTrack->second.hash != best->hash);
        game->putPartyMon(best->dec.data(), i, general);
    }
}

void Locator::putPartyWithBattleStats(const std::vector<PartyCopy>& parties, const SaveCandidate& cand,
                                      const uint8_t* ram, size_t size, std::vector<uint8_t>& general,
                                      std::array<bool, 6>& fromBattle)
{
    const PartyCopy* save = nullptr;
    const size_t at = game->livePartyOffset(ram, size, cand);
    for (const PartyCopy& p : parties)
        if (p.offset == at)
            save = &p;
    if (!save)
        return;
    const std::vector<BattleMonStats> stats = game->battleMonStats(ram, size, parties, cand);
    const size_t monSize = game->partyMonSize();
    if (parties.size() < 2)
        heldBattle.clear();   // Kampf komplett vorbei → nie alte Kampfwerte in die Oberwelt mitnehmen
    // Jedes Team-Pokémon entschlüsselt und sauber verschlüsselt wieder einsetzen (wie mergeParty): Zwischenstände, an
    // denen das Spiel gerade arbeitet, ergeben so immer dieselben Bytes. Im Kampf KP/KP max/Level aus dem Kampfsystem.
    for (int i = 0; i < save->count && i < 6; i++)
    {
        const PartyCopy::Mon& m = save->mons[size_t(i)];
        if (!m.valid)
            continue;
        const uint64_t saveHash = fingerprint(m.dec.data(), monSize);
        const BattleMonStats* use = nullptr;
        for (const BattleMonStats& b : stats)
            if (b.key == m.key && b.maxHp >= 1 && b.maxHp <= 999 && b.hp >= 0 && b.hp <= b.maxHp && b.level >= 1
                && b.level <= 100)
            {
                heldBattle[m.key] = {b, saveHash};
                use = &b;
                break;
            }
        if (!use && parties.size() >= 2)
        {
            // Kampfende-Übergang: das Spiel räumt die BattleMons ab, bevor es die neuen KP ins Live-Team kopiert.
            // Solange das BattleSetup noch steht und das Live-Team unverändert ist, letzten Kampfstand halten – sonst
            // springen die KP kurz auf den Vor-Kampf-Wert zurück.
            if (auto it = heldBattle.find(m.key); it != heldBattle.end())
            {
                if (it->second.saveHash == saveHash)
                    use = &it->second.stats;
                else
                    heldBattle.erase(it);   // Live-Team hat nachgezogen → direkt von dort lesen
            }
        }
        std::array<uint8_t, PK_MAX_PARTY_SIZE> dec = m.dec;
        if (use)
        {
            // Level, KP, KP max im Team-Zusatz: Gen 4/5 0x8C/0x8E/0x90, Gen 6 (PK6) 0xEC/0xF0/0xF2
            const bool pk6 = monSize == PK6_PARTY_SIZE;
            const size_t lv = pk6 ? 0xEC : 0x8C, hp = pk6 ? 0xF0 : 0x8E, max = pk6 ? 0xF2 : 0x90;
            dec[lv] = uint8_t(use->level);
            dec[hp] = uint8_t(use->hp);
            dec[hp + 1] = uint8_t(use->hp >> 8);
            dec[max] = uint8_t(use->maxHp);
            dec[max + 1] = uint8_t(use->maxHp >> 8);
        }
        fromBattle[size_t(i)] = dec != m.dec;
        game->putPartyMon(dec.data(), i, general);
    }
}

std::shared_ptr<const LiveSave> Locator::runSave() const
{
    if (st.state != LiveState::Live || !st.ticking || !published || published->address != st.address)
        return nullptr;
    return published;
}

bool Locator::update(const uint8_t* ram, size_t size, uint64_t frame)
{
    const auto t0 = std::chrono::steady_clock::now();
    auto finish = [&](bool result) {
        st.scanMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return result;
    };
    const uint64_t tick = ++st.reads;
    lastParties = game->findParties(ram, size);
    const std::vector<PartyCopy>& parties = lastParties;
    const std::vector<SaveCandidate> cands = game->saveBlocksFrom(parties, ram, size);
    st.candidates = int(cands.size());

    // Spielzeit jeder Kopie verfolgen: wann hat sie sich zuletzt bewegt?
    for (const SaveCandidate& c : cands)
    {
        auto it = tracks.find(c.offset);
        if (it == tracks.end())
            tracks[c.offset] = {c.playTime, 0, tick};
        else
        {
            if (it->second.playTime.totalSeconds() != c.playTime.totalSeconds())
                it->second.changed = tick;
            it->second.playTime = c.playTime;
            it->second.seen = tick;
        }
    }
    // Kopien, die lange nicht mehr gefunden wurden, vergessen (≈ 10 s)
    for (auto it = tracks.begin(); it != tracks.end();)
        it = tick - it->second.seen > 40 ? tracks.erase(it) : std::next(it);

    // Ein ungültiger Lesevorgang dazwischen setzt „zweimal gleich“ nicht zurück: zweimal derselbe gültige Inhalt
    // davor und danach ist ein fertiger Stand
    if (cands.empty())
    {
        noteProblem(true, current == SIZE_MAX ? "noch keine" : game->explainSaveBlock(ram, size, current));
        if (++missed >= LOST_AFTER && st.state == LiveState::Live)
        {
            st.state = LiveState::Lost;
            Log::write("Spielstand im RAM verloren (Reset, Titelbild oder anderes Spiel?) – letzter Stand bleibt stehen");
        }
        return finish(false);
    }
    missed = 0;

    // Auswahl: zuletzt weitergelaufene Spielzeit > höhere Spielzeit > bisherige Kopie > vordere Adresse
    const SaveCandidate* best = nullptr;
    auto better = [&](const SaveCandidate& a, const SaveCandidate& b) {
        const uint64_t ca = tracks[a.offset].changed, cb = tracks[b.offset].changed;
        if (ca != cb) return ca > cb;
        if (a.playTime.totalSeconds() != b.playTime.totalSeconds())
            return a.playTime.totalSeconds() > b.playTime.totalSeconds();
        if ((a.offset == current) != (b.offset == current)) return a.offset == current;
        return a.offset < b.offset;
    };
    for (const SaveCandidate& c : cands)
        if (!best || better(c, *best))
            best = &c;

    // Die bisherige Kopie fehlt gerade, ihre Spielzeit lief aber zuletzt (die andere steht) → sie ist nur kurz
    // ungültig, weil das Spiel daran schreibt. Nicht auf einen älteren Stand (z. B. den Ladepuffer) wechseln.
    if (current != SIZE_MAX && best->offset != current)
    {
        auto it = tracks.find(current);
        if (it != tracks.end() && it->second.changed > tracks[best->offset].changed)
        {
            noteProblem(true, game->explainSaveBlock(ram, size, current));
            return finish(false);
        }
    }

    bool switched = false;
    if (best->offset != current)
    {
        const std::string where = hex32(uint32_t(game->ramBase() + best->offset));
        Log::write((current == SIZE_MAX ? "Spielstand im RAM gefunden: " : "Andere Kopie ist jetzt live: ") + where
                   + " – Team " + std::to_string(best->partyCount) + ", Spielzeit " + timeText(best->playTime) + ", "
                   + std::to_string(cands.size()) + (cands.size() == 1 ? " Kopie" : " Kopien"));
        current = best->offset;
        haveLast = false;      // an der neuen Stelle erst wieder zweimal gleich lesen
        monTracks.clear();     // Beobachtungen gehörten zum alten Spielstand
        heldBattle.clear();
        switched = true;
    }
    st.address = uint32_t(game->ramBase() + current);
    st.playTime = best->playTime.totalSeconds();
    st.ticking = tracks[current].changed > 0 && best->canTick;

    // Spielstand herauskopieren und das Team je Pokémon aus der neuesten Kopie (im Kampf die Kampf-Kopie) einsetzen
    std::vector<uint8_t> general, storage;
    if (!game->cutSave(ram, size, *best, general, storage))
    {
        noteProblem(true, "liegt außerhalb des RAM");
        return finish(false);
    }
    std::array<bool, 6> fromBattle{};
    if (game->mergesBattleParties())
        mergeParty(parties, game->livePartyOffset(ram, size, *best), general, fromBattle, tick);
    else
        putPartyWithBattleStats(parties, *best, ram, size, general, fromBattle);

    const SaveRegions regions = game->saveRegions(general.data(), storage.data(), watch);
    const bool stable = haveLast && regions == last;
    if (!stable)
    {
        noteProblem(false, haveLast ? describeChanges(last, regions)
                                    : switched ? "Kopie gewechselt" : "erstes gültiges Lesen nach ungültigem");
        last = regions;
        haveLast = true;
        return finish(false);
    }
    endProblem();

    if (st.state == LiveState::Lost)
        Log::write("Spielstand im RAM wieder gefunden: " + hex32(st.address));
    st.state = LiveState::Live;
    uint64_t sig = regions.combined();
    for (int i = 0; i < 6; i++)
        sig = (sig ^ uint64_t(fromBattle[i])) * 0x100000001B3ull;   // Wechsel Kampf ↔ Spielstand zählt auch
    if (published && sig == publishedSig && published->address == st.address)
        return finish(false);

    auto out = std::make_shared<LiveSave>();
    out->game = game;
    out->address = st.address;
    out->general = std::move(general);
    out->storage = std::move(storage);
    out->frame = frame;
    out->partyFromBattle = fromBattle;
    published = std::move(out);
    publishedSig = sig;
    return finish(true);
}

} // namespace nuzlocke
