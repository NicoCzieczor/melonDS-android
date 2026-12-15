// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
// Spielmodul Platin – siehe game_platinum.h.

#include "nuzlocke/core/game_platinum.h"
#include "nuzlocke/core/pk4.h"

#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace nuzlocke {

namespace {

inline uint32_t u16(const uint8_t* b, size_t o) { return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8); }
inline uint32_t u32(const uint8_t* b, size_t o)
{
    return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8) | (uint32_t(b[o + 2]) << 16) | (uint32_t(b[o + 3]) << 24);
}

constexpr size_t BOX_BYTES = pt::BOX_SLOTS * PK4_BOX_SIZE;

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

// Kampfwerte im Team-Eintrag: Status, Level, KP, Werte bis hier – danach Brief (0x9C) und Sticker-Positionen (0xD4)
constexpr size_t PARTY_STATS_END = 0x9C;

// Ein Team-Eintrag: entschlüsselbar (auch als Zwischenstand), Art 1–493, Kampfwerte glaubhaft
bool decodePartyMon(const uint8_t* raw, PartyCopy::Mon& m)
{
    m.valid = decodePk4(raw, PK4_PARTY_SIZE, m.dec.data()) == Pk4Status::Ok;
    if (m.valid)
    {
        const uint32_t species = u16(m.dec.data(), 0x08);
        m.valid = species >= 1 && species <= 493 && partyStatsPlausible(m.dec.data());
    }
    // Brief und Sticker braucht PokéHub nicht, und als Zwischenstand sind sie unzuverlässig: Das Spiel entschlüsselt die
    // Kampfwerte Wort für Wort. Endet der Frame mittendrin, stimmen vorn Status, Level, KP und Werte schon, dahinter noch
    // nicht – bei jedem Lesen anders, und der Stand galt nie als „zweimal gleich“ (Nicos Test 13.12.2026: liest das
    // Spiel ständig ein Pokémon, z. B. Pokétch, kam 2–3 s lang kein neuer Stand). Deshalb immer leer.
    if (m.valid)
        std::memset(m.dec.data() + PARTY_STATS_END, 0, PK4_PARTY_SIZE - PARTY_STATS_END);
    m.key = m.valid ? monKey(m.dec.data()) : 0;
    return m.valid;
}

class PlatinumModule final : public GameModule
{
public:
    std::string key() const override { return "platinum"; }
    std::string dataFile() const override { return "pt-original.json"; }
    bool handles(const std::string& gameCode) const override { return gameCode.compare(0, 3, "CPU") == 0; }

    std::vector<PartyCopy> findParties(const uint8_t* ram, size_t size) const override
    {
        return pt::findParties(ram, size);
    }
    std::vector<SaveCandidate> saveBlocksFrom(const std::vector<PartyCopy>& parties, const uint8_t* ram,
                                              size_t size) const override
    {
        return pt::saveBlocksFrom(parties, ram, size);
    }
    std::string explainSaveBlock(const uint8_t* ram, size_t size, size_t offset) const override
    {
        return pt::explainSaveBlock(ram, size, offset);
    }
    bool cutSave(const uint8_t* ram, size_t size, const SaveCandidate& save, std::vector<uint8_t>& general,
                 std::vector<uint8_t>& storage) const override
    {
        const size_t offset = save.offset;
        if (offset > size || size - offset < pt::STORAGE_OFFSET + pt::STORAGE_SIZE)
            return false;
        const uint8_t* g = ram + offset;
        general.assign(g, g + pt::GENERAL_SIZE);
        storage.assign(g + pt::STORAGE_OFFSET, g + pt::STORAGE_OFFSET + pt::STORAGE_SIZE);
        return true;
    }
    size_t partyOffset() const override { return pt::PARTY_CAPACITY; }
    size_t partyMonSize() const override { return PK4_PARTY_SIZE; }
    void putPartyMon(const uint8_t* decrypted, int slot, std::vector<uint8_t>& general) const override
    {
        const size_t at = pt::PARTY + size_t(slot) * PK4_PARTY_SIZE;
        if (slot >= 0 && slot < 6 && at + PK4_PARTY_SIZE <= general.size())
            encryptPk4(decrypted, PK4_PARTY_SIZE, general.data() + at);
    }
    bool mergesBattleParties() const override { return true; }   // die Kampf-Kopie des Teams läuft live mit
    std::vector<BattleMonStats> battleMonStats(const uint8_t*, size_t, const std::vector<PartyCopy>&,
                                               const SaveCandidate&) const override
    {
        return {};
    }
    SaveRegions saveRegions(const uint8_t* general, const uint8_t* storage,
                            const std::vector<size_t>& watch) const override
    {
        return pt::saveRegions(general, storage, watch);
    }
    std::vector<size_t> watchedBytes(const GameData& d) const override { return watchedGeneralBytes(d); }

    SaveContents readSave(const GameData& d, const uint8_t* general, const uint8_t* storage) const override
    {
        return readSaveBlocks(d, general, storage);
    }

    std::vector<BattleCandidate> findBattles(const uint8_t* ram, size_t size,
                                             const std::vector<PartyCopy>& parties) const override
    {
        return pt::findBattles(ram, size, parties);
    }
    bool knowsBattleResult() const override { return true; }   // steht im Rest der FieldBattleDTO

    int starterMetLocation() const override { return 16; }   // Route 201 (wie Hub hub-save.js)
};

} // namespace

const GameModule& platinumModule()
{
    static const PlatinumModule module;
    return module;
}

namespace pt {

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
    const size_t need = GENERAL_SIZE + STORAGE_SIZE;
    for (const PartyCopy& p : parties)
    {
        if (!p.allValid() || p.offset < PARTY_CAPACITY)
            continue;
        const size_t block = p.offset - PARTY_CAPACITY;
        if (block + need > size)
            continue;
        const uint8_t* g = ram + block;
        const PlayTime time = readPlayTime(g);
        if (time.hours > 999 || time.minutes > 59 || time.seconds > 59)
            continue;
        // Mindestens ein Team-Pokémon muss dem Trainer des Blocks gehören (der Starter immer) – so fallen die
        // Kopien im Kampf weg, denn vor ihnen steht kein Trainer
        const uint32_t tid = u16(g, TRAINER + 0x10), sid = u16(g, TRAINER + 0x12);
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
    if (offset + GENERAL_SIZE + STORAGE_SIZE > size)
        return "liegt außerhalb des RAM";
    const uint8_t* g = ram + offset;
    if (u32(g, PARTY_CAPACITY) != 6)
        return "Team-Kopf: Kapazität " + std::to_string(u32(g, PARTY_CAPACITY)) + " statt 6";
    const uint32_t count = u32(g, PARTY_COUNT);
    if (count < 1 || count > 6)
        return "Team-Anzahl " + std::to_string(count);
    const PlayTime time = readPlayTime(g);
    if (time.hours > 999 || time.minutes > 59 || time.seconds > 59)
        return "Spielzeit unplausibel (" + timeText(time) + ")";

    const uint32_t tid = u16(g, TRAINER + 0x10), sid = u16(g, TRAINER + 0x12);
    bool own = false;
    uint8_t dec[PK4_PARTY_SIZE];
    for (uint32_t i = 0; i < count; i++)
    {
        const uint8_t* raw = g + PARTY + i * PK4_PARTY_SIZE;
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

SaveRegions saveRegions(const uint8_t* g, const uint8_t* s, const std::vector<size_t>& watch)
{
    SaveRegions r;
    r.add(SaveRegions::Trainer, 0, fingerprint(g + TRAINER, PLAY_TIME));        // Name, ID, Geld, Orden … (ohne Spielzeit)
    r.add(SaveRegions::PartyHead, 0, fingerprint(g + PARTY_CAPACITY, 8));       // Kapazität, Anzahl
    for (int i = 0; i < 6; i++)
        r.add(SaveRegions::Party, i, fingerprint(g + PARTY + i * PK4_PARTY_SIZE, PK4_PARTY_SIZE));
    r.add(SaveRegions::Daycare, 0, fingerprint(g + DAYCARE, 2 * PK4_PARTY_SIZE));
    for (int b = 0; b < BOX_COUNT; b++)
        r.add(SaveRegions::Box, b, fingerprint(s + BOXES + b * BOX_BYTES, BOX_BYTES));
    // Rest des Storage-Blocks (aktuelle Box, Boxnamen, Hintergründe) ohne Footer
    const size_t restStart = BOXES + BOX_COUNT * BOX_BYTES;
    r.add(SaveRegions::StorageRest, 0, fingerprint(s + restStart, STORAGE_SIZE - FOOTER_SIZE - restStart, fingerprint(s, BOXES)));
    uint64_t watched = FINGERPRINT_START;
    for (size_t o : watch)
        if (o < GENERAL_SIZE - FOOTER_SIZE)
            watched = fingerprint(g + o, 1, watched);
    r.add(SaveRegions::Watched, 0, watched);
    return r;
}

std::vector<BattleCandidate> findBattles(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties)
{
    using namespace battle;
    std::vector<BattleCandidate> out;
    if (parties.size() < 2 || size < DTO_SIZE)
        return out;
    std::unordered_map<uint32_t, const PartyCopy*> byAddr;
    for (const PartyCopy& p : parties)
        byAddr[MAIN_RAM_BASE + uint32_t(p.offset)] = &p;
    const uint32_t lo = MAIN_RAM_BASE, hi = MAIN_RAM_BASE + uint32_t(size);
    auto partyAt = [&](uint32_t addr) -> const PartyCopy* {
        if (addr < lo || addr >= hi)
            return nullptr;
        auto it = byAddr.find(addr);
        return it == byAddr.end() ? nullptr : it->second;
    };

    for (size_t i = 0; i + DTO_SIZE <= size; i += 4)
    {
        // Schnellprüfung zuerst: Team-Zeiger 0 und 1 zeigen in den RAM
        const uint32_t a = u32(ram, i + DTO_PARTIES), b = u32(ram, i + DTO_PARTIES + 4);
        if (a < lo || a >= hi || b < lo || b >= hi)
            continue;
        const PartyCopy* own = partyAt(a);
        const PartyCopy* enemy = own ? partyAt(b) : nullptr;
        if (!enemy || enemy == own || enemy->count < 1 || !enemy->mons[0].valid)
            continue;
        const uint32_t type = u32(ram, i + DTO_TYPE);
        const uint32_t map = u32(ram, i + DTO_MAP);
        if ((type & ~0x7FFu) || map >= 0x1000)
            continue;

        BattleCandidate c;
        LiveBattle& lb = c.battle;
        lb.address = MAIN_RAM_BASE + uint32_t(i);
        lb.type = type;
        lb.status = u32(ram, i + DTO_STATUS);
        lb.map = int(map);
        const uint32_t label = u32(ram, i + DTO_LABEL);
        lb.label = label < 0x10000 ? int(label) : 0;
        for (size_t t = 0; t < 4; t++)
        {
            const uint32_t id = u32(ram, i + DTO_TRAINERS + 4 * t);
            lb.trainers[t] = id < 0x10000 ? int(id) : 0;
        }
        lb.firstKey = enemy->mons[0].key;
        auto addParty = [&](const PartyCopy& p) {
            for (int k = 0; k < p.count && k < 6; k++)
                if (p.mons[size_t(k)].valid)
                {
                    std::array<uint8_t, PK_MAX_PARTY_SIZE> raw{};
                    std::memcpy(raw.data(), ram + p.offset + 8 + size_t(k) * PK4_PARTY_SIZE, PK4_PARTY_SIZE);
                    lb.enemies.push_back(raw);
                }
        };
        addParty(*enemy);
        if (type & TWO_VS_TWO)
            if (const PartyCopy* second = partyAt(u32(ram, i + DTO_PARTIES + 12)); second && second != enemy && second != own)
                addParty(*second);

        c.rawResult = int(u32(ram, i + DTO_RESULT));
        // Läuft: Ergebnis noch offen (Bits 6/7 = Fluchtversuch zählen nicht) und das Gegner-Team liegt ein zweites
        // Mal im RAM – die Kopie, mit der das Kampfsystem rechnet
        bool copy = false;
        for (const PartyCopy& p : parties)
            copy = copy || (&p != enemy && p.count == enemy->count && p.mons[0].valid && p.mons[0].key == lb.firstKey);
        c.active = (c.rawResult & 0x3F) == 0 && copy;
        out.push_back(std::move(c));
    }
    return out;
}

} // namespace pt
} // namespace nuzlocke
