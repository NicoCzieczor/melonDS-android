// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
// Spielmodul Omega Rubin / Alpha Saphir – siehe game_oras.h, RAM-Aufbau CLAUDE.md 8.6.

#include "nuzlocke/core/game_oras.h"
#include "nuzlocke/core/pk4.h"
#include "nuzlocke/core/save_oras.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace nuzlocke {

std::string oras::titleCode(unsigned long long titleId)
{
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016llX", titleId);
    return buf;
}

namespace {

using namespace oras;

// Little Endian wie der 3DS (und alle Plattformen der App); memcpy wird zu einem einzigen Ladebefehl
inline uint32_t u16(const uint8_t* b, size_t o)
{
    uint16_t v;
    std::memcpy(&v, b + o, 2);
    return v;
}
inline uint32_t u32(const uint8_t* b, size_t o)
{
    uint32_t v;
    std::memcpy(&v, b + o, 4);
    return v;
}

// Merkzettel: zuletzt gefundenes SaveData- und GameData-Objekt. Jeder Lesevorgang fragt mehrmals danach (Teams,
// Spielstand, Kampf) – den ganzen Heap (14 MB) jedes Mal zu durchsuchen kostet Millisekunden. Gemerkte Stellen werden
// vor Gebrauch voll geprüft; passen sie nicht mehr (Neustart, anderes Spiel), wird gesucht wie ohne Merkzettel.
// Die Sperre macht das Modul weiter threadsicher (der Merkzettel ändert nie ein Ergebnis, nur die Dauer).
struct Hints
{
    std::mutex m;
    size_t saveData = SIZE_MAX, gameData = SIZE_MAX;
};
Hints& hints()
{
    static Hints h;
    return h;
}
size_t hintSave()
{
    std::lock_guard<std::mutex> lock(hints().m);
    return hints().saveData;
}
size_t hintGameData()
{
    std::lock_guard<std::mutex> lock(hints().m);
    return hints().gameData;
}
void remember(size_t saveData, size_t gameData)
{
    std::lock_guard<std::mutex> lock(hints().m);
    if (saveData != SIZE_MAX)
        hints().saveData = saveData;
    if (gameData != SIZE_MAX)
        hints().gameData = gameData;
}

// Zeiger (Adresse im Spiel) bei ram[o] → Offset in ram, wenn dahinter noch need Byte im Heap liegen; sonst SIZE_MAX
size_t ptrAt(const uint8_t* ram, size_t size, size_t o, size_t need = 1)
{
    if (o == SIZE_MAX || o > size || size - o < 4)
        return SIZE_MAX;
    const uint32_t p = u32(ram, o);
    if (p < RAM_BASE || p - RAM_BASE >= size || size - (p - RAM_BASE) < need)
        return SIZE_MAX;
    return size_t(p - RAM_BASE);
}

uint32_t addrOf(size_t offset) { return RAM_BASE + uint32_t(offset); }

// Block-Objekte, deren Daten erst bei +8 beginnen (Rest +4) – per CRC gegen das Verzeichnis an Nicos Dumps geprüft
// (scan6 blocks). Vermutlich Blöcke mit 8-Byte-Ausrichtung.
bool dataAt8(int block)
{
    return block == 3 || block == 7 || block == 11 || block == 17 || block == 35 || block == 38 || block == 54
           || block == 55;
}

constexpr int SPECIES_MAX = 721;

bool sameCode(const std::string& code, const char* title)
{
    if (code.size() != 16)
        return false;
    for (size_t i = 0; i < 16; i++)
        if (std::toupper(static_cast<unsigned char>(code[i])) != title[i])
            return false;
    return true;
}

} // namespace

// --- Strukturen ---

std::optional<SaveRef> oras::saveAt(const uint8_t* ram, size_t size, size_t saveData)
{
    const size_t footer = ptrAt(ram, size, saveData + SD_FOOTER, FOOTER_BEEF + 4 + BLOCK_COUNT * 8);
    if (footer == SIZE_MAX || footer < BEEF_TO_TABLE)
        return std::nullopt;
    SaveRef r;
    r.saveData = saveData;
    r.beef = footer + FOOTER_BEEF;
    if (u32(ram, r.beef) != BEEF || r.beef < BEEF_TO_TABLE)
        return std::nullopt;
    const size_t table = r.beef - BEEF_TO_TABLE;
    size_t filePos = 0;
    for (int i = 0; i < BLOCK_COUNT; i++)
    {
        const size_t e = r.beef + 4 + size_t(i) * 8;
        const uint32_t len = u32(ram, e);
        if (u16(ram, e + 4) != uint32_t(i) || len == 0 || filePos + len > BLOCK_TABLE)
            return std::nullopt;
        const size_t obj = ptrAt(ram, size, table + size_t(i) * 4, 8 + len);
        if (obj == SIZE_MAX || (i == 0 && obj != saveData + SD_FIRST_BLOCK))
            return std::nullopt;
        r.blocks[size_t(i)] = obj + (dataAt8(i) ? 8 : 4);
        r.lengths[size_t(i)] = len;
        r.fileOffsets[size_t(i)] = filePos;
        filePos = (filePos + len + 0x1FF) / 0x200 * 0x200;
    }
    // Lage der Blöcke, die PokéHub liest, muss zu save_oras.h passen (sonst ist es kein ORAS-Spielstand)
    if (r.fileOffsets[4] != SITUATION || r.fileOffsets[6] != PLAY_TIME || r.fileOffsets[11] != MISC
        || r.fileOffsets[12] != BOX_LAYOUT || r.fileOffsets[17] != TRAINER || r.fileOffsets[18] != PARTY
        || r.fileOffsets[19] != EVENT_WORK || r.fileOffsets[36] != HALL_OF_FAME || r.fileOffsets[38] != DAYCARE
        || r.fileOffsets[56] != BOXES)
        return std::nullopt;
    r.myStatusObject = u32(ram, table + 17 * 4);
    return r;
}

std::optional<SaveRef> oras::findSave(const uint8_t* ram, size_t size)
{
    if (const size_t h = hintSave(); h != SIZE_MAX && h < size)
        if (auto r = saveAt(ram, size, h))
            return r;
    // „BEEF“ im Footer → Zeigertabelle → erstes Block-Objekt − 8 = SaveData (dessen +4 zeigt auf den Footer)
    for (size_t o = BEEF_TO_TABLE; o + 4 <= size; o += 4)
    {
        if (u32(ram, o) != BEEF)
            continue;
        const size_t first = ptrAt(ram, size, o - BEEF_TO_TABLE);
        if (first == SIZE_MAX || first < SD_FIRST_BLOCK)
            continue;
        const size_t saveData = first - SD_FIRST_BLOCK;
        if (u32(ram, saveData + SD_FOOTER) != addrOf(o - FOOTER_BEEF))
            continue;
        if (auto r = saveAt(ram, size, saveData))
        {
            remember(saveData, SIZE_MAX);
            return r;
        }
    }
    return std::nullopt;
}

std::optional<PartyCopy> oras::readPokeParty(const uint8_t* ram, size_t size, size_t offset)
{
    if (offset == SIZE_MAX || offset > size || size - offset < PP_COUNT + 1)
        return std::nullopt;
    PartyCopy p;
    p.offset = offset;
    p.count = ram[offset + PP_COUNT];
    if (p.count > 6)
        return std::nullopt;
    for (int i = 0; i < p.count; i++)
    {
        const size_t obj = ptrAt(ram, size, offset + PP_MONS + size_t(i) * 4, PM_CALC + 4);
        const size_t core = ptrAt(ram, size, obj == SIZE_MAX ? SIZE_MAX : obj + PM_CORE, PK6_BOX_SIZE);
        const size_t calc = ptrAt(ram, size, obj == SIZE_MAX ? SIZE_MAX : obj + PM_CALC, PK6_CALC_SIZE);
        if (core == SIZE_MAX || calc == SIZE_MAX)
            return std::nullopt;   // kein PokeParty
        uint8_t raw[PK6_PARTY_SIZE];
        std::memcpy(raw, ram + core, PK6_BOX_SIZE);
        std::memcpy(raw + PK6_BOX_SIZE, ram + calc, PK6_CALC_SIZE);
        PartyCopy::Mon& m = p.mons[size_t(i)];
        const Pk4Status st = decodePk6(raw, PK6_PARTY_SIZE, m.dec.data());
        const int species = int(u16(m.dec.data(), 0x08));
        m.valid = st == Pk4Status::Ok && species >= 1 && species <= SPECIES_MAX && partyStatsPlausible6(m.dec.data());
        m.key = m.valid ? monKey6(m.dec.data()) : 0;
    }
    return p;
}

std::optional<PlayTime> oras::gameDataPlayTime(const uint8_t* ram, size_t size, size_t gameData)
{
    const size_t pt = ptrAt(ram, size, gameData + GD_PLAY_TIME, PT_TIME + 4);
    if (pt == SIZE_MAX)
        return std::nullopt;
    PlayTime t;
    t.hours = int(u16(ram, pt + PT_TIME));
    t.minutes = ram[pt + PT_TIME + 2];
    t.seconds = ram[pt + PT_TIME + 3];
    if (t.hours > 999 || t.minutes > 59 || t.seconds > 59)
        return std::nullopt;
    return t;
}

int oras::gameDataZone(const uint8_t* ram, size_t size, size_t gameData)
{
    if (gameData == SIZE_MAX || gameData + GD_ZONE + 2 > size)
        return -1;
    return int(u16(ram, gameData + GD_ZONE));
}

std::optional<size_t> oras::gameDataParty(const uint8_t* ram, size_t size, size_t gameData)
{
    const size_t p = ptrAt(ram, size, gameData + GD_PARTY, PP_COUNT + 1);
    if (p == SIZE_MAX)
        return std::nullopt;
    return p;
}

std::optional<size_t> oras::findGameData(const uint8_t* ram, size_t size, const SaveRef& save)
{
    // Zeigt auf SaveData (an Nicos Dumps zeigen zwei Strukturen dorthin), hat PokeParty und Spielzeit
    const uint32_t target = addrOf(save.saveData);
    auto valid = [&](size_t o) {
        if (o + GD_ZONE + 2 > size || u32(ram, o + GD_SAVE_DATA) != target)
            return false;
        const std::optional<size_t> party = gameDataParty(ram, size, o);
        return party && readPokeParty(ram, size, *party) && gameDataPlayTime(ram, size, o);
    };
    if (const size_t h = hintGameData(); h != SIZE_MAX && valid(h))
        return h;
    for (size_t o = 0; o + GD_ZONE + 2 <= size; o += 4)
        if (u32(ram, o + GD_SAVE_DATA) == target && valid(o))
        {
            remember(SIZE_MAX, o);
            return o;
        }
    return std::nullopt;
}

std::vector<BattleSetupRef> oras::findBattleSetups(const uint8_t* ram, size_t size, const SaveRef& save)
{
    // Zeigt auf MyStatus (Block 17), GameData und MyItem (Block 1) – das Kampfsystem hat eine eigene Struktur mit
    // MyStatus-Zeiger, aber ohne die anderen beiden. Im Kampf zeigen +0x7C/+0x80 auf zwei Teams mit gültigen Pokémon;
    // danach sind beide 0 und der Zustand 2 (Rest mit Ergebnis).
    std::vector<BattleSetupRef> out;
    const std::optional<size_t> gd = findGameData(ram, size, save);
    if (!gd)
        return out;
    const uint32_t gameData = addrOf(*gd), myItem = addrOf(save.blocks[1] - 4);
    for (size_t o = BS_MY_STATUS; o + 4 <= size; o += 4)
    {
        if (u32(ram, o) != save.myStatusObject)
            continue;
        const size_t bs = o - BS_MY_STATUS;
        if (bs + BS_RESULT + 4 > size || u32(ram, bs + BS_GAME_DATA) != gameData || u32(ram, bs + BS_MY_ITEM) != myItem)
            continue;
        const std::optional<PartyCopy> own = readPokeParty(ram, size, ptrAt(ram, size, bs + BS_PARTY_OWN));
        const std::optional<PartyCopy> foe = readPokeParty(ram, size, ptrAt(ram, size, bs + BS_PARTY_FOE));
        if (own && foe && own->count >= 1 && foe->count >= 1 && own->mons[0].valid && foe->mons[0].valid)
            out.push_back({bs, true});
        // Am Kampfende nullt ORAS zuerst die Team-Zeiger (Ergebnis steht schon in BS_RESULT) und setzt BS_STATE erst
        // ≈ 0,5–1 s später von 1 auf 2 – beide Zustände zählen als Rest (nicht 0 = noch im Aufbau).
        else if (u32(ram, bs + BS_PARTY_OWN) == 0 && u32(ram, bs + BS_PARTY_FOE) == 0
                 && (u32(ram, bs + BS_STATE) == BS_STATE_RUNNING || u32(ram, bs + BS_STATE) == BS_STATE_DONE))
            out.push_back({bs, false});
    }
    return out;
}

std::optional<BattleSetupRef> oras::findBattleSetup(const uint8_t* ram, size_t size, const SaveRef& save)
{
    for (const BattleSetupRef& b : findBattleSetups(ram, size, save))
        if (b.running)
            return b;
    return std::nullopt;
}

int oras::battleResult(uint8_t raw)
{
    switch (raw)
    {
    case BATTLE_RESULT_DEFEAT: return battle::Lose;
    case BATTLE_RESULT_VICTORY: return battle::Win;
    case BATTLE_RESULT_DRAW: return battle::Draw;
    case BATTLE_RESULT_FLEE: return battle::PlayerFled;
    case BATTLE_RESULT_FLEE_FOE: return battle::EnemyFled;
    case BATTLE_RESULT_CAPTURE: return battle::Captured;
    default: return battle::Unknown;
    }
}

std::vector<BattleMonStats> oras::findBattleMons(const uint8_t* ram, size_t size)
{
    // Ein BattleMon zeigt auf ein PokemonParam (Kampf-Kopie) – dessen Box-Teil liefert Schlüssel und Art
    std::unordered_map<size_t, std::pair<uint64_t, int>> params;   // PokemonParam → Schlüssel, Art (0 = ungültig)
    std::vector<BattleMonStats> out;
    for (size_t o = 0; o + BM_LEVEL + 1 <= size; o += 4)
    {
        if (u32(ram, o + BM_SRC) - RAM_BASE >= size)   // zuerst das Billigste: zeigt +0 in den Heap?
            continue;
        const int species = int(u16(ram, o + BM_SPECIES)), maxHp = int(u16(ram, o + BM_MAX_HP)),
                  hp = int(u16(ram, o + BM_HP)), level = ram[o + BM_LEVEL];
        if (species < 1 || species > SPECIES_MAX || maxHp < 1 || maxHp > 999 || hp > maxHp || level < 1 || level > 100)
            continue;
        const size_t obj = ptrAt(ram, size, o + BM_SRC, PM_CALC + 4);
        if (obj == SIZE_MAX)
            continue;
        auto it = params.find(obj);
        if (it == params.end())
        {
            std::pair<uint64_t, int> v{0, 0};
            const size_t core = ptrAt(ram, size, obj + PM_CORE, PK6_BOX_SIZE);
            if (core != SIZE_MAX)
            {
                uint8_t dec[PK6_PARTY_SIZE];
                if (decodePk6(ram + core, PK6_BOX_SIZE, dec) == Pk4Status::Ok)
                    v = {monKey6(dec), int(u16(dec, 0x08))};
            }
            it = params.emplace(obj, v).first;
        }
        if (it->second.second != species)
            continue;
        // Zwei Sätze (wie S2/W2), an den Dumps immer gleich – der erste gilt
        const uint64_t key = it->second.first;
        if (std::none_of(out.begin(), out.end(), [&](const BattleMonStats& s) { return s.key == key; }))
            out.push_back({key, hp, maxHp, level});
    }
    return out;
}

namespace {

class OrasModule final : public GameModule
{
public:
    std::string key() const override { return "oras"; }
    std::string dataFile() const override { return "oras-original.json"; }
    bool handles(const std::string& gameCode) const override
    {
        return sameCode(gameCode, TITLE_OR) || sameCode(gameCode, TITLE_AS);
    }
    uint32_t ramBase() const override { return RAM_BASE; }

    // --- RAM ---
    std::vector<PartyCopy> findParties(const uint8_t* ram, size_t size) const override
    {
        // Live-Team (GameData → PokeParty), im Kampf dazu die Teams aus dem BattleSetup (eigene Kopie, Gegner)
        std::vector<PartyCopy> out;
        const std::optional<SaveRef> save = findSave(ram, size);
        const std::optional<size_t> gd = save ? findGameData(ram, size, *save) : std::nullopt;
        if (!gd)
            return out;
        if (auto p = gameDataParty(ram, size, *gd))
            if (auto party = readPokeParty(ram, size, *p))
                out.push_back(*party);
        if (auto bs = findBattleSetup(ram, size, *save))
            for (size_t slot : {BS_PARTY_OWN, BS_PARTY_FOE})
                if (auto party = readPokeParty(ram, size, ptrAt(ram, size, bs->offset + slot)))
                    if (std::none_of(out.begin(), out.end(), [&](const PartyCopy& c) { return c.offset == party->offset; }))
                        out.push_back(*party);
        return out;
    }

    std::vector<SaveCandidate> saveBlocksFrom(const std::vector<PartyCopy>& parties, const uint8_t* ram,
                                              size_t size) const override
    {
        // Genau ein Spielstand. Gilt, sobald GameData da ist und das Team glaubhaft (wie bei S2/W2 schon auf dem
        // Titelbild – dort steht die Spielzeit, der Run zählt also noch nicht)
        const std::optional<SaveRef> save = findSave(ram, size);
        const std::optional<size_t> gd = save ? findGameData(ram, size, *save) : std::nullopt;
        const std::optional<size_t> party = gd ? gameDataParty(ram, size, *gd) : std::nullopt;
        const std::optional<PlayTime> time = gd ? gameDataPlayTime(ram, size, *gd) : std::nullopt;
        if (!party || !time)
            return {};
        for (const PartyCopy& p : parties)
            if (p.offset == *party && p.allValid())
            {
                SaveCandidate c;
                c.offset = save->saveData;
                c.partyCount = p.count;
                c.playTime = *time;
                c.aux = *gd;
                // Titelbild (auch nach einem Neustart): Spielzeit = gespeicherte Spielzeit (Block 6). Erst wenn sie
                // darüber hinausläuft, wird gespielt. Direkt nach dem Speichern ist sie kurz gleich – dann zählt der
                // Run eine Sekunde lang nicht mit, das schadet nicht.
                const uint8_t* saved = ram + save->blocks[6];
                c.canTick = !(int(u16(saved, 0)) == time->hours && saved[2] == time->minutes && saved[3] == time->seconds);
                return {c};
            }
        return {};
    }

    std::string explainSaveBlock(const uint8_t* ram, size_t size, size_t offset) const override
    {
        const std::optional<SaveRef> save = saveAt(ram, size, offset);
        if (!save)
            return "ORAS: Spielstand-Objekt passt nicht mehr (Verzeichnis „BEEF“ oder Block-Zeiger)";
        const std::optional<size_t> gd = findGameData(ram, size, *save);
        if (!gd)
            return "ORAS: keine GameData mit Team und Spielzeit";
        const std::optional<size_t> at = gameDataParty(ram, size, *gd);
        const std::optional<PartyCopy> p = at ? readPokeParty(ram, size, *at) : std::nullopt;
        if (!p || p->count == 0)
            return "ORAS: Team leer";
        for (int i = 0; i < p->count; i++)
            if (!p->mons[size_t(i)].valid)
                return "ORAS: Team-Platz " + std::to_string(i + 1) + " nicht lesbar (Spiel schreibt gerade?)";
        return "ORAS: ?";
    }

    bool cutSave(const uint8_t* ram, size_t size, const SaveCandidate& cand, std::vector<uint8_t>& general,
                 std::vector<uint8_t>& storage) const override
    {
        const std::optional<SaveRef> save = saveAt(ram, size, cand.offset);
        if (!save || cand.aux == SIZE_MAX)
            return false;
        const std::optional<size_t> partyAt = gameDataParty(ram, size, cand.aux);
        const std::optional<PartyCopy> party = partyAt ? readPokeParty(ram, size, *partyAt) : std::nullopt;
        const std::optional<PlayTime> time = gameDataPlayTime(ram, size, cand.aux);
        const int zone = gameDataZone(ram, size, cand.aux);
        if (!party || !time || zone < 0 || save->beef < 0x10 || save->beef - 0x10 + 0x200 > size)
            return false;

        // Datei „main“ aus den 58 Blöcken und dem Footer
        general.assign(SAVE_SIZE, 0);
        storage.clear();
        for (size_t i = 0; i < size_t(BLOCK_COUNT); i++)
            std::memcpy(general.data() + save->fileOffsets[i], ram + save->blocks[i], save->lengths[i]);
        std::memcpy(general.data() + BLOCK_TABLE, ram + save->beef - 0x10, 0x200);

        // Was nur GameData live hat, dort einsetzen, wo das Spiel es beim Speichern ablegt
        general[PLAY_TIME] = uint8_t(time->hours);
        general[PLAY_TIME + 1] = uint8_t(time->hours >> 8);
        general[PLAY_TIME + 2] = uint8_t(time->minutes);
        general[PLAY_TIME + 3] = uint8_t(time->seconds);
        general[PLAYER_ZONE] = uint8_t(zone);
        general[PLAYER_ZONE + 1] = uint8_t(zone >> 8);
        std::memset(general.data() + PARTY, 0, 6 * PK6_PARTY_SIZE);
        for (int i = 0; i < party->count; i++)
            putPartyMon(party->mons[size_t(i)].dec.data(), i, general);
        general[PARTY_COUNT] = uint8_t(party->count);
        return true;
    }

    size_t partyOffset() const override { return PARTY; }
    size_t livePartyOffset(const uint8_t* ram, size_t size, const SaveCandidate& save) const override
    {
        const std::optional<size_t> p = save.aux == SIZE_MAX ? std::nullopt : gameDataParty(ram, size, save.aux);
        return p ? *p : SIZE_MAX;
    }
    size_t partyMonSize() const override { return PK6_PARTY_SIZE; }
    void putPartyMon(const uint8_t* decrypted, int slot, std::vector<uint8_t>& general) const override
    {
        const size_t at = PARTY + size_t(slot) * PK6_PARTY_SIZE;
        if (slot >= 0 && slot < 6 && at + PK6_PARTY_SIZE <= general.size())
            encryptPk6(decrypted, PK6_PARTY_SIZE, general.data() + at);
    }
    // Die Kampf-Kopien des Teams führen die KP nicht mit – die stehen in den BattleMons (wie S2/W2)
    bool mergesBattleParties() const override { return false; }
    std::vector<BattleMonStats> battleMonStats(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties,
                                               const SaveCandidate&) const override
    {
        // Nur während eines Kampfs – Reste der BattleMons bleiben nach dem Kampf liegen. Ob einer läuft, weiß schon
        // findParties: Nur dann kommen zum Live-Team die Teams aus dem BattleSetup dazu.
        if (parties.size() < 2)
            return {};
        return findBattleMons(ram, size);
    }

    SaveRegions saveRegions(const uint8_t* s, const uint8_t* storage, const std::vector<size_t>& watch) const override
    {
        (void)storage;
        SaveRegions r;
        // Trainer (MyStatus) und Geld/Orden; die Spielzeit steht in einem eigenen Block und bleibt draußen
        uint64_t trainer = fingerprint(s + TRAINER, 0x170);
        trainer = fingerprint(s + MONEY, 5, trainer);
        r.add(SaveRegions::Trainer, 0, trainer);
        r.add(SaveRegions::PartyHead, 0, fingerprint(s + PARTY_COUNT, 1));
        for (int i = 0; i < 6; i++)
            r.add(SaveRegions::Party, i, fingerprint(s + PARTY + size_t(i) * PK6_PARTY_SIZE, PK6_PARTY_SIZE));
        r.add(SaveRegions::Daycare, 0, fingerprint(s + DAYCARE, 0x3E0));
        for (int b = 0; b < BOX_COUNT; b++)
            r.add(SaveRegions::Box, b,
                  fingerprint(s + BOXES + size_t(b) * BOX_SLOTS * PK6_BOX_SIZE, size_t(BOX_SLOTS) * PK6_BOX_SIZE));
        r.add(SaveRegions::StorageRest, 0, fingerprint(s + BOX_LAYOUT, 0x440));
        uint64_t watched = FINGERPRINT_START;
        for (size_t o : watch)
            if (o < SAVE_SIZE)
                watched = fingerprint(s + o, 1, watched);
        r.add(SaveRegions::Watched, 0, watched);
        return r;
    }
    std::vector<size_t> watchedBytes(const GameData&) const override
    {
        // Ortswechsel und Ruhmeshalle (Champ geschafft) sofort bemerken; Orden hängen schon im Trainer-Block (MONEY + 4)
        return {PLAYER_ZONE, PLAYER_ZONE + 1, HALL_OF_FAME, HALL_OF_FAME + 1};
    }

    SaveContents readSave(const GameData& d, const uint8_t* general, const uint8_t*) const override
    {
        return readSaveORAS(d, general);
    }

    // --- Kämpfe (Phase 4 Teil 3) ---
    std::vector<BattleCandidate> findBattles(const uint8_t* ram, size_t size,
                                             const std::vector<PartyCopy>& parties) const override
    {
        std::vector<BattleCandidate> out;
        // Kein Kampf läuft → findParties hat nur das Live-Team gefunden. Ein Rest wird nur gebraucht, wenn gerade ein
        // Kampf zu Ende geht – dann sucht BattleWatch ohnehin weiter (findet hier den Rest mit Ergebnis).
        const std::optional<SaveRef> save = findSave(ram, size);
        const std::optional<size_t> gd = save ? findGameData(ram, size, *save) : std::nullopt;
        if (!gd)
            return out;
        (void)parties;
        for (const BattleSetupRef& bs : findBattleSetups(ram, size, *save))
        {
            const uint8_t* b = ram + bs.offset;
            BattleCandidate c;
            LiveBattle& lb = c.battle;
            lb.address = addrOf(bs.offset);
            lb.map = gameDataZone(ram, size, *gd);
            lb.label = int(u16(b, BS_LOCATION));
            if (u32(b, BS_TRAINER) == 1)
                lb.type |= battle::TRAINER;
            c.active = bs.running;
            if (bs.running)
            {
                const std::optional<PartyCopy> foe = readPokeParty(ram, size, ptrAt(ram, size, bs.offset + BS_PARTY_FOE));
                for (int i = 0; foe && i < foe->count; i++)
                    if (foe->mons[size_t(i)].valid)
                    {
                        std::array<uint8_t, PK_MAX_PARTY_SIZE> raw{};
                        encryptPk6(foe->mons[size_t(i)].dec.data(), PK6_PARTY_SIZE, raw.data());
                        lb.enemies.push_back(raw);
                    }
                lb.firstKey = foe ? foe->mons[0].key : 0;
                // Mehrere wilde Gegner (Horde / Doppel): zählt nicht als Begegnung (ORAS Phase 6). Trainer-Doppelkämpfe
                // und Static-Flags kennt das Modul noch nicht (kein Dump vorhanden).
                if (!(lb.type & battle::TRAINER) && lb.enemies.size() >= 2)
                    lb.type |= battle::DOUBLES;
                // ORAS legt BattleSetup + Gegner-Team schon beim Angeln an, bevor überhaupt ein Kampf startet – entkommt
                // das Pokémon an der Angel, verschwindet die Struktur ohne Kampf. Ein echter Kampf startet erst, wenn
                // BS_STATE == 1 und die Kampf-Engine ein BattleMon für den Gegner angelegt hat.
                const auto bms = findBattleMons(ram, size);
                const bool hasFoeMon = lb.firstKey != 0
                                       && std::any_of(bms.begin(), bms.end(),
                                                      [&](const BattleMonStats& m) { return m.key == lb.firstKey; });
                c.canStart = (u32(b, BS_STATE) == BS_STATE_RUNNING) && hasFoeMon;
                c.rawResult = 0;   // steht im Kampf schon auf „Sieg“ – erst der Rest danach zählt
            }
            else
                c.rawResult = battleResult(b[BS_RESULT]);   // Rest: kein Gegner mehr (firstKey 0), nur die Stelle
            out.push_back(std::move(c));
        }
        return out;
    }
    bool knowsBattleResult() const override { return true; }

    int starterMetLocation() const override { return 204; }   // Route 101, Lv 5 (wie Hub hub-save.js starterMet)

    BattleTrace battleTrace(const uint8_t* ram, size_t size, const std::vector<PartyCopy>&,
                            const GameData*) const override
    {
        BattleTrace t;
        const std::optional<SaveRef> save = findSave(ram, size);
        const std::optional<size_t> gd = save ? findGameData(ram, size, *save) : std::nullopt;
        if (!gd)
            return t;
        const uint32_t gameData = addrOf(*gd), myItem = addrOf(save->blocks[1] - 4);
        std::string out;
        for (size_t o = BS_MY_STATUS; o + 4 <= size; o += 4)
        {
            if (u32(ram, o) != save->myStatusObject)
                continue;
            const size_t bs = o - BS_MY_STATUS;
            if (bs + BS_RESULT + 4 > size || u32(ram, bs + BS_GAME_DATA) != gameData
                || u32(ram, bs + BS_MY_ITEM) != myItem)
                continue;
            const uint32_t st = u32(ram, bs + BS_STATE);
            const uint32_t res = u32(ram, bs + BS_RESULT);
            const uint32_t ownP = u32(ram, bs + BS_PARTY_OWN);
            const uint32_t foeP = u32(ram, bs + BS_PARTY_FOE);
            const auto own = readPokeParty(ram, size, ptrAt(ram, size, bs + BS_PARTY_OWN));
            const auto foe = readPokeParty(ram, size, ptrAt(ram, size, bs + BS_PARTY_FOE));
            const bool running = own && foe && own->count >= 1 && foe->count >= 1 && own->mons[0].valid
                                 && foe->mons[0].valid;
            if (running)
            {
                t.present = true;
                t.result = int(res & 0xFF);
            }
            char buf[192];
            std::snprintf(buf, sizeof buf, "BS@%08X st=%u res=0x%X own=%08X(%s) foe=%08X(%s)",
                          addrOf(bs), unsigned(st), unsigned(res), unsigned(ownP), own ? "ok" : "-",
                          unsigned(foeP), foe ? "ok" : "-");
            if (!out.empty())
                out += " | ";
            out += buf;
        }
        // Live-Team Slot 0 KP + BattleMon KP (zeigt genau, wann GameData nachzieht)
        if (const auto lp = gameDataParty(ram, size, *gd))
            if (const auto party = readPokeParty(ram, size, *lp); party && party->count > 0 && party->mons[0].valid)
            {
                const uint8_t* d = party->mons[0].dec.data();
                const uint64_t k0 = party->mons[0].key;
                char buf[96];
                std::snprintf(buf, sizeof buf, " live0=%u/%u", unsigned(u16(d, 0xF0)), unsigned(u16(d, 0xF2)));
                out += buf;
                const auto bms = findBattleMons(ram, size);
                int bmHp = -1, bmMax = -1;
                for (const BattleMonStats& m : bms)
                    if (m.key == k0)
                    {
                        bmHp = m.hp;
                        bmMax = m.maxHp;
                        break;
                    }
                if (bmHp >= 0)
                    std::snprintf(buf, sizeof buf, " bm0=%d/%d(n=%zu)", bmHp, bmMax, bms.size());
                else
                    std::snprintf(buf, sizeof buf, " bm0=-(n=%zu)", bms.size());
                out += buf;
            }
        t.text = std::move(out);
        return t;
    }
};

} // namespace

const GameModule& orasModule()
{
    static const OrasModule module;
    return module;
}

} // namespace nuzlocke
