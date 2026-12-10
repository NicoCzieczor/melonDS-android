// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/locator.h"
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

// FNV-1a (64 Bit) über einen Bereich – Fingerabdruck für „hat sich etwas geändert?“
constexpr uint64_t FNV_START = 0xCBF29CE484222325ull;
uint64_t fnv(const uint8_t* p, size_t n, uint64_t h = FNV_START)
{
    for (size_t i = 0; i < n; i++)
    {
        h ^= p[i];
        h *= 0x100000001B3ull;
    }
    return h;
}

constexpr size_t BOX_BYTES = pt::BOX_SLOTS * PK4_BOX_SIZE;

std::string hex32(uint32_t v)
{
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%08X", unsigned(v));
    return buf;
}

std::string hex16(uint32_t v)
{
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%04X", unsigned(v));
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

uint64_t monKey(const uint8_t* d)
{
    return (uint64_t(u32(d, 0)) << 32) | (uint64_t(u16(d, 0x0C)) << 16) | u16(d, 0x0E);
}

bool PartyCopy::allValid() const
{
    for (int i = 0; i < count; i++)
        if (!mons[i].valid)
            return false;
    return count > 0;
}

namespace {

// Ein Team-Eintrag: entschlüsselbar (auch als Zwischenstand), Art 1–493, Kampfwerte glaubhaft
bool decodePartyMon(const uint8_t* raw, PartyCopy::Mon& m)
{
    m.valid = decodePk4(raw, PK4_PARTY_SIZE, m.dec.data()) == Pk4Status::Ok;
    if (m.valid)
    {
        const uint32_t species = u16(m.dec.data(), 0x08);
        m.valid = species >= 1 && species <= 493 && partyStatsPlausible(m.dec.data());
    }
    m.key = m.valid ? monKey(m.dec.data()) : 0;
    return m.valid;
}

} // namespace

std::vector<PartyCopy> findParties(const uint8_t* ram, size_t size)
{
    std::vector<PartyCopy> out;
    // o = Position der Kapazität, 4-Byte-ausgerichtet
    for (size_t o = 0; o + 8 <= size; o += 4)
    {
        if (u32(ram, o) != 6)
            continue;
        const uint32_t count = u32(ram, o + 4);
        if (count < 1 || count > 6)
            continue;
        const size_t first = o + 8;
        if (first + count * PK4_PARTY_SIZE > size)
            continue;
        PartyCopy p;
        p.offset = o;
        p.count = int(count);
        // Vorfilter: einer der ersten beiden Plätze muss gültig sein – sonst ist es (fast sicher) kein Team
        const bool v0 = decodePartyMon(ram + first, p.mons[0]);
        const bool v1 = count > 1 && decodePartyMon(ram + first + PK4_PARTY_SIZE, p.mons[1]);
        if (!v0 && !v1)
            continue;
        for (uint32_t i = 2; i < count; i++)
            decodePartyMon(ram + first + i * PK4_PARTY_SIZE, p.mons[i]);
        out.push_back(std::move(p));
    }
    return out;
}

std::vector<SaveCandidate> saveBlocksFrom(const std::vector<PartyCopy>& parties, const uint8_t* ram, size_t size)
{
    std::vector<SaveCandidate> out;
    const size_t need = pt::GENERAL_SIZE + pt::STORAGE_SIZE;
    for (const PartyCopy& p : parties)
    {
        if (!p.allValid() || p.offset < pt::PARTY_CAPACITY)
            continue;
        const size_t block = p.offset - pt::PARTY_CAPACITY;
        if (block + need > size)
            continue;
        const uint8_t* g = ram + block;
        const PlayTime time = readPlayTime(g);
        if (time.hours > 999 || time.minutes > 59 || time.seconds > 59)
            continue;
        // Mindestens ein Team-Pokémon muss dem Trainer des Blocks gehören (der Starter immer) – so fallen die
        // Kopien im Kampf weg, denn vor ihnen steht kein Trainer
        const uint32_t tid = u16(g, pt::TRAINER + 0x10), sid = u16(g, pt::TRAINER + 0x12);
        bool own = false;
        for (int i = 0; i < p.count; i++)
            own = own || (u16(p.mons[i].dec.data(), 0x0C) == tid && u16(p.mons[i].dec.data(), 0x0E) == sid);
        if (own)
            out.push_back({block, p.count, time});
    }
    return out;
}

std::vector<SaveCandidate> findSaveBlocks(const uint8_t* ram, size_t size)
{
    return saveBlocksFrom(findParties(ram, size), ram, size);
}

std::string explainSaveBlock(const uint8_t* ram, size_t size, size_t offset)
{
    if (offset + pt::GENERAL_SIZE + pt::STORAGE_SIZE > size)
        return "liegt außerhalb des RAM";
    const uint8_t* g = ram + offset;
    if (u32(g, pt::PARTY_CAPACITY) != 6)
        return "Team-Kopf: Kapazität " + std::to_string(u32(g, pt::PARTY_CAPACITY)) + " statt 6";
    const uint32_t count = u32(g, pt::PARTY_COUNT);
    if (count < 1 || count > 6)
        return "Team-Anzahl " + std::to_string(count);
    const PlayTime time = readPlayTime(g);
    if (time.hours > 999 || time.minutes > 59 || time.seconds > 59)
        return "Spielzeit unplausibel (" + timeText(time) + ")";

    const uint32_t tid = u16(g, pt::TRAINER + 0x10), sid = u16(g, pt::TRAINER + 0x12);
    bool own = false;
    uint8_t dec[PK4_PARTY_SIZE];
    for (uint32_t i = 0; i < count; i++)
    {
        const uint8_t* raw = g + pt::PARTY + i * PK4_PARTY_SIZE;
        const std::string slot = "Team-Platz " + std::to_string(i + 1) + " von " + std::to_string(count);
        const Pk4Status status = decodePk4(raw, PK4_PARTY_SIZE, dec);   // versucht verschlüsselt und offen
        if (status == Pk4Status::Empty)
            return slot + ": leer";
        if (status == Pk4Status::BadChecksum)
            return slot + ": Prüfsumme falsch (verschlüsselt und offen), Flags " + hex16(u16(raw, 4));
        const uint32_t species = u16(dec, 0x08);
        if (species < 1 || species > 493)
            return slot + ": Art " + std::to_string(species);
        if (!partyStatsPlausible(dec))
            return slot + ": Kampfwerte unplausibel, verschlüsselt und offen (Lv " + std::to_string(dec[0x8C]) + ", KP "
                   + std::to_string(u16(dec, 0x8E)) + "/" + std::to_string(u16(dec, 0x90)) + ")";
        own = own || (u16(dec, 0x0C) == tid && u16(dec, 0x0E) == sid);
    }
    return own ? "sieht gültig aus" : "kein Team-Pokémon gehört dem Trainer des Blocks";
}

bool SaveRegions::operator==(const SaveRegions& o) const
{
    return trainer == o.trainer && partyHead == o.partyHead && daycare == o.daycare && storageRest == o.storageRest
           && watched == o.watched && std::equal(party, party + 6, o.party) && std::equal(boxes, boxes + pt::BOX_COUNT, o.boxes);
}

uint64_t SaveRegions::combined() const
{
    uint64_t parts[5 + 6 + pt::BOX_COUNT] = {trainer, partyHead, daycare, storageRest, watched};
    std::copy(party, party + 6, parts + 5);
    std::copy(boxes, boxes + pt::BOX_COUNT, parts + 11);
    return fnv(reinterpret_cast<const uint8_t*>(parts), sizeof parts);
}

SaveRegions saveRegions(const uint8_t* g, const uint8_t* s, const std::vector<size_t>& watch)
{
    SaveRegions r;
    r.watched = FNV_START;
    for (size_t o : watch)
        if (o < pt::GENERAL_SIZE - pt::FOOTER_SIZE)
            r.watched = fnv(g + o, 1, r.watched);
    r.trainer = fnv(g + pt::TRAINER, pt::PLAY_TIME);                       // Name, ID, Geld, Orden … (ohne Spielzeit)
    r.partyHead = fnv(g + pt::PARTY_CAPACITY, 8);                           // Kapazität, Anzahl
    for (int i = 0; i < 6; i++)
        r.party[i] = fnv(g + pt::PARTY + i * PK4_PARTY_SIZE, PK4_PARTY_SIZE);
    r.daycare = fnv(g + pt::DAYCARE, 2 * PK4_PARTY_SIZE);
    for (int b = 0; b < pt::BOX_COUNT; b++)
        r.boxes[b] = fnv(s + pt::BOXES + b * BOX_BYTES, BOX_BYTES);
    // Rest des Storage-Blocks (aktuelle Box, Boxnamen, Hintergründe) ohne Footer
    const size_t restStart = pt::BOXES + pt::BOX_COUNT * BOX_BYTES;
    r.storageRest = fnv(s + restStart, pt::STORAGE_SIZE - pt::FOOTER_SIZE - restStart, fnv(s, pt::BOXES));
    return r;
}

std::string describeChanges(const SaveRegions& a, const SaveRegions& b)
{
    std::string out;
    auto add = [&](const std::string& s) { out += (out.empty() ? "" : ", ") + s; };
    if (a.trainer != b.trainer) add("Trainer");
    if (a.partyHead != b.partyHead) add("Team-Anzahl");
    for (int i = 0; i < 6; i++)
        if (a.party[i] != b.party[i]) add("Team-Platz " + std::to_string(i + 1));
    if (a.daycare != b.daycare) add("Pension");
    for (int i = 0; i < pt::BOX_COUNT; i++)
        if (a.boxes[i] != b.boxes[i]) add("Box " + std::to_string(i + 1));
    if (a.storageRest != b.storageRest) add("Boxnamen/aktuelle Box");
    if (a.watched != b.watched) add("Story-Marker/Ort");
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
            const uint64_t h = fnv(m.dec.data(), PK4_PARTY_SIZE);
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
        encryptPk4(best->dec.data(), PK4_PARTY_SIZE, general.data() + pt::PARTY + i * PK4_PARTY_SIZE);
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
    lastParties = findParties(ram, size);
    const std::vector<PartyCopy>& parties = lastParties;
    const std::vector<SaveCandidate> cands = saveBlocksFrom(parties, ram, size);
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
        noteProblem(true, current == SIZE_MAX ? "noch keine" : explainSaveBlock(ram, size, current));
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
            noteProblem(true, explainSaveBlock(ram, size, current));
            return finish(false);
        }
    }

    bool switched = false;
    if (best->offset != current)
    {
        const std::string where = hex32(uint32_t(MAIN_RAM_BASE + best->offset));
        Log::write((current == SIZE_MAX ? "Spielstand im RAM gefunden: " : "Andere Kopie ist jetzt live: ") + where
                   + " – Team " + std::to_string(best->partyCount) + ", Spielzeit " + timeText(best->playTime) + ", "
                   + std::to_string(cands.size()) + (cands.size() == 1 ? " Kopie" : " Kopien"));
        current = best->offset;
        haveLast = false;      // an der neuen Stelle erst wieder zweimal gleich lesen
        monTracks.clear();     // Beobachtungen gehörten zum alten Spielstand
        switched = true;
    }
    st.address = uint32_t(MAIN_RAM_BASE + current);
    st.playTime = best->playTime.totalSeconds();
    st.ticking = tracks[current].changed > 0;

    const uint8_t* g = ram + current;
    const uint8_t* s = g + pt::STORAGE_OFFSET;
    // Team je Pokémon aus der neuesten Kopie (im Kampf die Kampf-Kopie) in eine Kopie des General-Blocks einsetzen
    std::vector<uint8_t> general(g, g + pt::GENERAL_SIZE);
    std::array<bool, 6> fromBattle{};
    mergeParty(parties, current + pt::PARTY_CAPACITY, general, fromBattle, tick);

    const SaveRegions regions = saveRegions(general.data(), s, watch);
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
    out->address = st.address;
    out->general = std::move(general);
    out->storage.assign(s, s + pt::STORAGE_SIZE);
    out->frame = frame;
    out->partyFromBattle = fromBattle;
    published = std::move(out);
    publishedSig = sig;
    return finish(true);
}

} // namespace nuzlocke
