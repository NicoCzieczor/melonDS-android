// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
// Spielmodul Schwarz 2 / Weiß 2 – siehe game_b2w2.h.

#include "nuzlocke/core/game_b2w2.h"
#include "nuzlocke/core/game_data.h"
#include "nuzlocke/core/pk4.h"
#include "nuzlocke/core/save_b2w2.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace nuzlocke {

namespace {

using namespace b2w2;

inline uint32_t u16(const uint8_t* b, size_t o) { return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8); }
inline uint32_t u32(const uint8_t* b, size_t o)
{
    return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8) | (uint32_t(b[o + 2]) << 16) | (uint32_t(b[o + 3]) << 24);
}

constexpr int SPECIES_MAX = 649;               // Genesect – letzte Art in Gen 5
constexpr size_t PARTY_STATS_END = 0x9C;       // Kampfwerte bis hier, dahinter Brief (wie Platin)
constexpr size_t BOX_BYTES = size_t(BOX_SLOTS) * PK4_BOX_SIZE;

// DS-Zeiger in den Main-RAM → Offset; SIZE_MAX = zeigt woanders hin. need = so viele Byte müssen dahinter lesbar sein.
size_t ptrAt(const uint8_t* ram, size_t size, size_t o, size_t need = 1)
{
    const uint32_t p = u32(ram, o);
    if (p < MAIN_RAM_BASE || p - MAIN_RAM_BASE >= size || size - (p - MAIN_RAM_BASE) < need)
        return SIZE_MAX;
    return size_t(p - MAIN_RAM_BASE);
}

bool plausible(const PlayTime& t) { return t.hours <= 999 && t.minutes <= 59 && t.seconds <= 59; }

std::string timeText(const PlayTime& t)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "%d:%02d:%02d", t.hours, t.minutes, t.seconds);
    return buf;
}

// Ein Team-Eintrag (220 Byte): entschlüsselbar (auch als Zwischenstand), Art 1–649, Kampfwerte glaubhaft. Brief und
// Sticker dahinter immer leer – als Zwischenstand sind sie Zufall (Nicos Test 13.12.2026, game_platinum.cpp).
bool decodePartyMon(const uint8_t* raw, PartyCopy::Mon& m)
{
    m.dec.fill(0);
    m.valid = decodePk4(raw, PK5_PARTY_SIZE, m.dec.data()) == Pk4Status::Ok;
    if (m.valid)
    {
        const uint32_t species = u16(m.dec.data(), 0x08);
        m.valid = species >= 1 && species <= SPECIES_MAX && partyStatsPlausible(m.dec.data());
    }
    if (m.valid)
        std::memset(m.dec.data() + PARTY_STATS_END, 0, m.dec.size() - PARTY_STATS_END);
    m.key = m.valid ? monKey(m.dec.data()) : 0;
    return m.valid;
}

const PartyCopy* partyAt(const std::vector<PartyCopy>& parties, size_t offset)
{
    for (const PartyCopy& p : parties)
        if (p.offset == offset)
            return &p;
    return nullptr;
}

// Kampfart von S2/W2 → PokéHub-Bits (battle.h, Platin-Werte)
uint32_t battleTypeBits(uint32_t type, uint32_t style, uint32_t flags, uint8_t multiMode)
{
    uint32_t bits = 0;
    switch (type)
    {
    case BTL_TYPE_WILD: break;
    case BTL_TYPE_TRAINER: bits |= battle::TRAINER; break;
    case BTL_TYPE_FACILITY: bits |= battle::TRAINER | battle::FRONTIER; break;
    case BTL_TYPE_COMM: bits |= battle::LINK; break;
    case BTL_TYPE_CAPTURE_DEMO: bits |= battle::CATCH_TUTORIAL; break;
    default: break;
    }
    if (style != BTL_STYLE_SINGLE)
        bits |= battle::DOUBLES;   // Doppel-, Dreier- und Rotationskampf: mehr als ein Gegner zugleich
    if (flags & SETUP_FLAG_ROAMING)
        bits |= battle::ROAMER;
    if (multiMode == MULTI_TRAINER_2V2 || multiMode == MULTI_TRAINER_1V2)
        bits |= battle::TWO_VS_TWO;
    if (multiMode == MULTI_TRAINER_2V2 || multiMode == MULTI_WILD_MULTI)
        bits |= battle::AI | battle::DOUBLES;   // mit KI-Partner (Begleiter) – zählt wie ein Doppelkampf
    return bits;
}

// BattleSetup.result (BATTLE_RESULT_*) im laufenden Kampf → PokéHub-Ergebnis (battle::Result), Unknown = noch offen.
// „Sieg“ (1) steht schon ab Kampfbeginn drin – zählt nur, wenn alle Gegner besiegt sind (allFainted wird nur dann
// ausgerechnet, kostet einen Durchlauf über den RAM).
template <typename F>
int battleResult(uint32_t result, F allFainted)
{
    switch (result)
    {
    case BATTLE_RESULT_DEFEAT: return battle::Lose;
    case BATTLE_RESULT_VICTORY: return allFainted() ? battle::Win : battle::Unknown;
    case BATTLE_RESULT_DRAW: return battle::Draw;
    case BATTLE_RESULT_FLEE: return battle::PlayerFled;
    case BATTLE_RESULT_FLEE_FOE: return battle::EnemyFled;
    case BATTLE_RESULT_CAPTURE: return battle::Captured;
    default: return battle::Unknown;
    }
}

// Mitschnitt (GameModule::battleTrace): BattleSetup roh als eine Log-Zeile. Findet findBattleSetup nichts, wird nach
// einem Rest gesucht (zeigt noch auf die GameData, Kampfart/Stil/Orden/Fangplatz glaubhaft) – „Rest?“ im Text.
BattleTrace traceBattle(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties, const GameData* d)
{
    BattleTrace t;
    const std::optional<SaveDataRef> ref = findSaveData(ram, size);
    const std::optional<size_t> gd = ref ? findGameData(ram, size, *ref) : std::nullopt;
    if (!gd)
        return t;
    std::optional<size_t> bs = findBattleSetup(ram, size, *gd, parties);
    const bool rest = !bs;
    if (rest)
    {
        const uint32_t g = MAIN_RAM_BASE + uint32_t(*gd);
        for (size_t o = 0; o + BS_SIZE <= size && !bs; o += 4)
            if (u32(ram, o + BS_GAME_DATA) == g && u32(ram, o + BS_TYPE) <= BTL_TYPE_CAPTURE_DEMO
                && u32(ram, o + BS_STYLE) <= BTL_STYLE_ROTATION && ram[o + BS_BADGES] <= 8
                && ram[o + BS_CAPTURED_SLOT] <= 6 && ram[o + BS_MULTI_MODE] <= MULTI_WILD_MULTI
                && int(u16(ram, o + BS_ZONE)) < ZONE_COUNT_MAX && ptrAt(ram, size, o + BS_PARTIES) != SIZE_MAX)
                bs = o;
        if (!bs)
            return t;
    }
    const uint8_t* b = ram + *bs;
    const uint32_t flags = u32(b, BS_FLAGS);
    static const std::pair<uint32_t, const char*> flagNames[] = {
        {SETUP_FLAG_FISHING, "Angeln"}, {SETUP_FLAG_LEGENDARY, "Legendär"}, {SETUP_FLAG_ROAMING, "Wanderer"},
        {SETUP_FLAG_DREAM, "Traum"}, {SETUP_FLAG_DARK_GRASS, "dunkles Gras"}, {SETUP_FLAG_BOXES_FULL, "Boxen voll"},
        {SETUP_FLAG_AMBUSH, "Hinterhalt"}, {SETUP_FLAG_NO_BLACKOUT, "ohne Ohnmacht"}, {SETUP_FLAG_N_POKEMON, "N"},
        {SETUP_FLAG_EFFECT_ENCOUNTER, "Phänomen"}, {SETUP_FLAG_DISGUISED, "getarnt"}, {SETUP_FLAG_NO_BALLS, "keine Bälle"}};
    std::string flagText;
    for (const auto& [bit, name] : flagNames)
        if (flags & bit)
            flagText += std::string(flagText.empty() ? "" : ", ") + name;
    const int zone = int(u16(b, BS_ZONE));
    const NamePair* place = d ? d->mapLocation(zone) : nullptr;
    t.result = int(u32(b, BS_RESULT));
    char head[320];
    std::snprintf(head, sizeof head,
                  "%s 0x%08X: Art %u, Stil %u, Multi %u, Flags 0x%X%s%s%s, Zone %d%s%s%s, Ergebnis %d, Fangplatz %u",
                  rest ? "Rest? BattleSetup" : "BattleSetup", unsigned(MAIN_RAM_BASE + *bs), unsigned(u32(b, BS_TYPE)),
                  unsigned(u32(b, BS_STYLE)), unsigned(b[BS_MULTI_MODE]), unsigned(flags),
                  flagText.empty() ? "" : " (", flagText.c_str(), flagText.empty() ? "" : ")", zone,
                  place ? " (" : "", place ? place->de.c_str() : "", place ? ")" : "", t.result,
                  unsigned(b[BS_CAPTURED_SLOT]));
    t.text = head;
    // Gegner (Team 1 und 3) mit KP aus den BattleMons
    const std::vector<BattleMonStats> live = findBattleMons(ram, size, parties);
    for (size_t slot : {size_t(1), size_t(3)})
    {
        const size_t at = ptrAt(ram, size, *bs + BS_PARTIES + 4 * slot);
        if (at == SIZE_MAX)
            continue;
        const PartyCopy* p = partyAt(parties, at);
        t.text += " | Team " + std::to_string(slot) + ":";
        if (!p)
        {
            t.text += " ?";
            continue;
        }
        for (int k = 0; k < p->count && k < 6; k++)
        {
            const PartyCopy::Mon& m = p->mons[size_t(k)];
            if (!m.valid)
            {
                t.text += " (ungültig)";
                continue;
            }
            const int species = int(u16(m.dec.data(), 0x08));
            std::string name = d && species <= d->speciesCount() ? d->species[size_t(species)].de : "#" + std::to_string(species);
            char buf[96];
            std::snprintf(buf, sizeof buf, " %s Lv%u %x-%u-%u", name.c_str(), unsigned(m.dec[0x8C]),
                          unsigned(m.key >> 32), unsigned((m.key >> 16) & 0xFFFF), unsigned(m.key & 0xFFFF));
            t.text += buf;
            for (const BattleMonStats& s : live)
                if (s.key == m.key)
                {
                    t.text += " " + std::to_string(s.hp) + "/" + std::to_string(s.maxHp);
                    break;
                }
            t.foes.push_back(m.key);
        }
    }
    t.present = !rest;
    return t;
}

class B2W2Module final : public GameModule
{
public:
    std::string key() const override { return "b2w2"; }
    std::string dataFile() const override { return "b2w2-original.json"; }
    bool handles(const std::string& gameCode) const override
    {
        return gameCode.compare(0, 3, "IRE") == 0 || gameCode.compare(0, 3, "IRD") == 0;
    }

    std::vector<PartyCopy> findParties(const uint8_t* ram, size_t size) const override
    {
        return b2w2::findParties(ram, size);
    }

    std::vector<SaveCandidate> saveBlocksFrom(const std::vector<PartyCopy>& parties, const uint8_t* ram,
                                              size_t size) const override
    {
        // Genau ein Live-Spielstand (SaveData→data) – gültig, wenn sein Team ganz lesbar ist
        const std::optional<SaveDataRef> ref = findSaveData(ram, size);
        if (!ref)
            return {};
        const PartyCopy* p = partyAt(parties, ref->area + PARTY.offset);
        if (!p || !p->allValid())
            return {};
        SaveCandidate c;
        c.offset = ref->area;
        c.partyCount = p->count;
        // Laufende Spielzeit aus GameData; ohne GameData (Titelbild) die gespeicherte – die steht still
        c.playTime = readPlayTimeB2W2(ram + ref->area);
        c.canTick = false;
        if (const std::optional<size_t> gd = findGameData(ram, size, *ref))
            if (const std::optional<PlayTime> t = gameDataPlayTime(ram, size, *gd))
            {
                c.playTime = *t;
                c.aux = *gd;
                c.canTick = true;
            }
        if (!plausible(c.playTime))
            return {};
        return {c};
    }

    std::string explainSaveBlock(const uint8_t* ram, size_t size, size_t offset) const override
    {
        const std::optional<SaveDataRef> ref = findSaveData(ram, size);
        if (!ref)
            return "SaveData-Struktur nicht gefunden";
        if (ref->area != offset)
            return "SaveData zeigt jetzt auf einen anderen Spielstand";
        if (offset + DATA_SIZE > size)
            return "liegt außerhalb des RAM";
        const uint8_t* s = ram + offset;
        if (u32(s, PARTY_CAPACITY) != 6)
            return "Team-Kopf: Kapazität " + std::to_string(u32(s, PARTY_CAPACITY)) + " statt 6";
        const uint32_t count = u32(s, PARTY_COUNT);
        if (count < 1 || count > 6)
            return "Team-Anzahl " + std::to_string(count);
        uint8_t dec[PK4_PARTY_SIZE] = {};
        for (uint32_t i = 0; i < count; i++)
        {
            const uint8_t* raw = s + PARTY_MONS + i * PK5_PARTY_SIZE;
            const std::string slot = "Team-Platz " + std::to_string(i + 1) + " von " + std::to_string(count);
            const Pk4Status status = decodePk4(raw, PK5_PARTY_SIZE, dec);
            if (status == Pk4Status::Empty)
                return slot + ": leer";
            if (status == Pk4Status::BadChecksum)
                return slot + ": Prüfsumme falsch (verschlüsselt und offen)";
            const uint32_t species = u16(dec, 0x08);
            if (species < 1 || species > SPECIES_MAX)
                return slot + ": Art " + std::to_string(species);
            if (!partyStatsPlausible(dec))
                return slot + ": Kampfwerte unplausibel (Lv " + std::to_string(dec[0x8C]) + ", KP "
                       + std::to_string(u16(dec, 0x8E)) + "/" + std::to_string(u16(dec, 0x90)) + ")";
        }
        const PlayTime t = readPlayTimeB2W2(s);
        if (!plausible(t))
            return "Spielzeit unplausibel (" + timeText(t) + ")";
        return "sieht gültig aus";
    }

    bool cutSave(const uint8_t* ram, size_t size, const SaveCandidate& save, std::vector<uint8_t>& general,
                 std::vector<uint8_t>& storage) const override
    {
        if (save.offset > size || size - save.offset < DATA_SIZE)
            return false;
        general.assign(ram + save.offset, ram + save.offset + DATA_SIZE);
        storage.clear();
        // Was das Spiel beim Speichern aus GameData zurückschreibt (GameData_SaveBackup): Spielzeit in den Trainer-
        // Block, Zone in den Spieler-Block. Nur in unsere Kopie – der RAM bleibt unberührt.
        general[PLAY_TIME] = uint8_t(save.playTime.hours);
        general[PLAY_TIME + 1] = uint8_t(save.playTime.hours >> 8);
        general[PLAY_TIME + 2] = uint8_t(save.playTime.minutes);
        general[PLAY_TIME + 3] = uint8_t(save.playTime.seconds);
        if (save.aux != SIZE_MAX)
        {
            const int zone = gameDataZone(ram, size, save.aux);
            if (zone >= 0)
            {
                general[PLAYER_ZONE] = uint8_t(zone);
                general[PLAYER_ZONE + 1] = uint8_t(zone >> 8);
            }
        }
        return true;
    }
    size_t partyOffset() const override { return PARTY.offset; }
    size_t partyMonSize() const override { return PK5_PARTY_SIZE; }
    void putPartyMon(const uint8_t* decrypted, int slot, std::vector<uint8_t>& general) const override
    {
        const size_t at = PARTY_MONS + size_t(slot) * PK5_PARTY_SIZE;
        if (slot >= 0 && slot < 6 && at + PK5_PARTY_SIZE <= general.size())
            encryptPk4(decrypted, PK5_PARTY_SIZE, general.data() + at);
    }
    bool mergesBattleParties() const override { return false; }   // KP der Kampf-Kopien laufen nicht live
    std::vector<BattleMonStats> battleMonStats(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties,
                                               const SaveCandidate& save) const override
    {
        // Nur während eines Kampfs (BattleSetup da) – Reste der BattleMons zeigen nach dem Kampf ins Leere
        if (save.aux == SIZE_MAX || !findBattleSetup(ram, size, save.aux, parties))
            return {};
        return findBattleMons(ram, size, parties);
    }

    SaveRegions saveRegions(const uint8_t* s, const uint8_t* storage, const std::vector<size_t>& watch) const override
    {
        (void)storage;
        SaveRegions r;
        // Trainer ohne Spielzeit, dazu Geld und Orden (Block 52: nur die ersten 8 Byte – dahinter stehen Zähler wie
        // Begegnungen per C-Gear, die sich ohne Zutun ändern könnten)
        uint64_t trainer = fingerprint(s + TRAINER.offset, PLAY_TIME - TRAINER.offset);
        trainer = fingerprint(s + PLAY_TIME + 4, TRAINER.offset + TRAINER.size - PLAY_TIME - 4, trainer);
        trainer = fingerprint(s + MONEY, 8, trainer);
        r.add(SaveRegions::Trainer, 0, trainer);
        r.add(SaveRegions::PartyHead, 0, fingerprint(s + PARTY_CAPACITY, 8));
        for (int i = 0; i < 6; i++)
            r.add(SaveRegions::Party, i, fingerprint(s + PARTY_MONS + size_t(i) * PK5_PARTY_SIZE, PK5_PARTY_SIZE));
        r.add(SaveRegions::Daycare, 0, fingerprint(s + DAYCARE.offset, DAYCARE.size));
        for (int b = 0; b < BOX_COUNT; b++)
            r.add(SaveRegions::Box, b, fingerprint(s + BOX_FIRST.offset + size_t(b) * BOX_STRIDE, BOX_BYTES));
        r.add(SaveRegions::StorageRest, 0, fingerprint(s + BOX_LAYOUT.offset, BOX_LAYOUT.size));
        uint64_t watched = FINGERPRINT_START;
        for (size_t o : watch)
            if (o < DATA_SIZE)
                watched = fingerprint(s + o, 1, watched);
        r.add(SaveRegions::Watched, 0, watched);
        return r;
    }
    std::vector<size_t> watchedBytes(const GameData& d) const override
    {
        // Ortswechsel und Story-Marker (Top-Vier-Flags, „Spiel durchgespielt“) sofort sehen
        std::vector<size_t> out = storyMarkerBytesB2W2(d);
        out.push_back(PLAYER_ZONE);
        out.push_back(PLAYER_ZONE + 1);
        return out;
    }

    SaveContents readSave(const GameData& d, const uint8_t* general, const uint8_t*) const override
    {
        return readSaveB2W2(d, general);
    }

    std::vector<BattleCandidate> findBattles(const uint8_t* ram, size_t size,
                                             const std::vector<PartyCopy>& parties) const override
    {
        const std::optional<SaveDataRef> ref = findSaveData(ram, size);
        const std::optional<size_t> gd = ref ? findGameData(ram, size, *ref) : std::nullopt;
        const std::optional<size_t> bs = gd ? findBattleSetup(ram, size, *gd, parties) : std::nullopt;
        if (!bs)
            return {};
        const uint8_t* b = ram + *bs;
        BattleCandidate c;
        LiveBattle& lb = c.battle;
        lb.address = MAIN_RAM_BASE + uint32_t(*bs);
        const uint32_t flags = u32(b, BS_FLAGS);
        const uint8_t multiMode = b[BS_MULTI_MODE];
        lb.type = battleTypeBits(u32(b, BS_TYPE), u32(b, BS_STYLE), flags, multiMode);
        const int zone = int(u16(b, BS_ZONE));
        lb.map = zone < ZONE_COUNT_MAX ? zone : -1;
        // Wie ein Static (beim Erhalten frei, CLAUDE.md 10.1): Legendäre, N's Pokémon, Traum-Pokémon, als Item getarnte
        // (Skript-Kämpfe) und alles in einer Verborgenen Lichtung. Angeln und Phänomene (rauschendes Gras, Staubwolke,
        // Wasserblasen, Flugschatten) zählen normal (Nico 15.12.2026).
        if ((flags & (SETUP_FLAG_LEGENDARY | SETUP_FLAG_N_POKEMON | SETUP_FLAG_DREAM | SETUP_FLAG_DISGUISED))
            || zone == ZONE_HIDDEN_GROTTO)
            lb.status |= battle::STATUS_LEGENDARY;
        for (size_t t = 0; t < 4; t++)
        {
            const size_t tr = ptrAt(ram, size, *bs + BS_TRAINERS + 4 * t, 4);
            const uint32_t id = tr == SIZE_MAX ? 0 : u32(ram, tr);
            lb.trainers[t] = id < 0x10000 ? int(id) : 0;
        }
        const PartyCopy* firstEnemy = nullptr;
        std::vector<uint64_t> enemyKeys;
        auto addParty = [&](size_t slotPtr) {
            const size_t at = ptrAt(ram, size, *bs + slotPtr);
            const PartyCopy* p = at == SIZE_MAX ? nullptr : partyAt(parties, at);
            if (!p || p == firstEnemy)
                return;
            if (!firstEnemy)
                firstEnemy = p;
            for (int k = 0; k < p->count && k < 6; k++)
                if (p->mons[size_t(k)].valid)
                {
                    std::array<uint8_t, PK_MAX_PARTY_SIZE> raw{};
                    std::memcpy(raw.data(), ram + p->offset + 8 + size_t(k) * PK5_PARTY_SIZE, PK5_PARTY_SIZE);
                    lb.enemies.push_back(raw);
                    enemyKeys.push_back(p->mons[size_t(k)].key);
                    if (!lb.firstKey)
                        lb.firstKey = p->mons[size_t(k)].key;
                }
        };
        addParty(BS_PARTIES + 4);                 // Gegner
        if (multiMode == MULTI_TRAINER_2V2 || multiMode == MULTI_TRAINER_1V2 || multiMode == MULTI_WILD_MULTI)
            addParty(BS_PARTIES + 12);            // zweiter Gegner auf Platz 3
        // Das BattleSetup gibt es nur während des Kampfs (danach sofort überschrieben, kein Rest wie bei Platin). Das
        // Ergebnis steht aber schon drin, bevor es verschwindet (Mitschnitt 15.12.2026, CLAUDE.md 8.5): Fang ≈ 7 s
        // vorher, Flucht ≈ 1 s. „Sieg“ steht von Anfang an drin → nur Sieg, wenn alle Gegner 0 KP haben. BattleWatch
        // merkt sich das letzte eindeutige Ergebnis.
        c.active = true;
        c.rawResult = battleResult(u32(b, BS_RESULT), [&] {
            if (enemyKeys.empty())
                return false;
            const std::vector<BattleMonStats> live = findBattleMons(ram, size, parties);
            for (uint64_t k : enemyKeys)
            {
                auto it = std::find_if(live.begin(), live.end(), [&](const BattleMonStats& s) { return s.key == k; });
                if (it == live.end() || it->hp != 0)
                    return false;
            }
            return true;
        });
        return {c};
    }
    bool knowsBattleResult() const override { return true; }

    int starterMetLocation() const override { return 117; }   // Eventura City (Aspertia), Lv 5

    BattleTrace battleTrace(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties,
                            const GameData* d) const override
    {
        return traceBattle(ram, size, parties, d);
    }
    StoryLayout storyLayout() const override
    {
        return {EVENT_VARS, EVENT_VAR_FIRST, EVENT_VAR_COUNT, EVENT_FLAGS, EVENT_FLAG_COUNT};
    }
};

} // namespace

const GameModule& b2w2Module()
{
    static const B2W2Module module;
    return module;
}

namespace b2w2 {

std::optional<SaveDataRef> findSaveData(const uint8_t* ram, size_t size)
{
    for (size_t o = 0; o + SD_END <= size; o += 4)
    {
        // Seltenstes zuerst: die Magic. (Die statische Tabelle im ARM9 hat dieselben ersten vier Wörter, aber keine
        // Größe und keinen data-Zeiger – CLAUDE.md 8.5.)
        if (u32(ram, o + SD_MAGIC) != MAGIC || u32(ram, o) != 0 || u32(ram, o + SD_BACKUP) != AREA_SIZE
            || u32(ram, o + SD_SIZE) != AREA_SIZE || u32(ram, o + SD_DATA_SIZE) != DATA_SIZE)
            continue;
        const size_t area = ptrAt(ram, size, o + SD_DATA, DATA_SIZE);
        if (area != SIZE_MAX)
            return SaveDataRef{o, area};
    }
    return std::nullopt;
}

std::optional<size_t> findGameData(const uint8_t* ram, size_t size, const SaveDataRef& save)
{
    const uint32_t bag = MAIN_RAM_BASE + uint32_t(save.area + BAG_BLOCK);
    const uint32_t party = MAIN_RAM_BASE + uint32_t(save.area + PARTY.offset);
    const uint32_t saveData = MAIN_RAM_BASE + uint32_t(save.saveData);
    for (size_t o = GD_BAG; o + 8 <= size; o += 4)
    {
        if (u32(ram, o) != bag || u32(ram, o + 4) != party)
            continue;
        const size_t g = o - GD_BAG;
        if (g + GD_SIZE > size)
            continue;
        // Gegenprobe: GameData → SaveControl → SaveData
        const size_t sc = ptrAt(ram, size, g + GD_SAVE_CONTROL, SC_SAVE_DATA + 4);
        if (sc == SIZE_MAX || u32(ram, sc + SC_SAVE_DATA) != saveData)
            continue;
        return g;
    }
    return std::nullopt;
}

std::optional<PlayTime> gameDataPlayTime(const uint8_t* ram, size_t size, size_t gameData)
{
    const size_t pt = ptrAt(ram, size, gameData + GD_PLAY_TIME, 4);
    if (pt == SIZE_MAX)
        return std::nullopt;
    const PlayTime t{int(u16(ram, pt)), ram[pt + 2], ram[pt + 3]};
    if (!plausible(t))
        return std::nullopt;
    return t;
}

int gameDataZone(const uint8_t* ram, size_t size, size_t gameData)
{
    if (gameData + GD_ZONE + 2 > size)
        return -1;
    const int zone = int(u16(ram, gameData + GD_ZONE));
    return zone < ZONE_COUNT_MAX ? zone : -1;
}

std::optional<size_t> findBattleSetup(const uint8_t* ram, size_t size, size_t gameData,
                                      const std::vector<PartyCopy>& parties)
{
    const uint32_t gd = MAIN_RAM_BASE + uint32_t(gameData);
    for (size_t o = 0; o + BS_SIZE <= size; o += 4)
    {
        if (u32(ram, o + BS_GAME_DATA) != gd)
            continue;
        if (u32(ram, o + BS_TYPE) > BTL_TYPE_CAPTURE_DEMO || u32(ram, o + BS_STYLE) > BTL_STYLE_ROTATION)
            continue;
        const size_t own = ptrAt(ram, size, o + BS_PARTIES);
        if (own != SIZE_MAX && partyAt(parties, own))
            return o;
    }
    return std::nullopt;
}

std::vector<PartyCopy> findParties(const uint8_t* ram, size_t size)
{
    std::vector<PartyCopy> out;
    for (size_t o = 0; o + 8 <= size; o += 4)
    {
        if (u32(ram, o) != 6)
            continue;
        const uint32_t count = u32(ram, o + 4);
        if (count < 1 || count > 6)
            continue;
        const size_t first = o + 8;
        if (first + count * PK5_PARTY_SIZE > size)
            continue;
        PartyCopy p;
        p.offset = o;
        p.count = int(count);
        const bool v0 = decodePartyMon(ram + first, p.mons[0]);
        const bool v1 = count > 1 && decodePartyMon(ram + first + PK5_PARTY_SIZE, p.mons[1]);
        if (!v0 && !v1)
            continue;
        for (uint32_t i = 2; i < count; i++)
            decodePartyMon(ram + first + i * PK5_PARTY_SIZE, p.mons[i]);
        out.push_back(std::move(p));
    }
    return out;
}

std::vector<BattleMonStats> findBattleMons(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties)
{
    // Jeder Team-Platz jeder gefundenen Team-Struktur ist ein mögliches Ziel von BattleMon.src
    std::unordered_map<uint32_t, const PartyCopy::Mon*> slots;
    uint32_t lo = UINT32_MAX, hi = 0;
    for (const PartyCopy& p : parties)
        for (int k = 0; k < p.count && k < 6; k++)
            if (p.mons[size_t(k)].valid)
            {
                const uint32_t a = MAIN_RAM_BASE + uint32_t(p.offset + 8 + size_t(k) * PK5_PARTY_SIZE);
                slots[a] = &p.mons[size_t(k)];
                lo = std::min(lo, a);
                hi = std::max(hi, a);
            }
    std::vector<BattleMonStats> out;
    if (slots.empty())
        return out;
    for (size_t o = 0; o + BM_LEVEL + 1 <= size; o += 4)
    {
        const uint32_t src = u32(ram, o + BM_SRC);
        if (src < lo || src > hi)
            continue;
        auto it = slots.find(src);
        if (it == slots.end())
            continue;
        const PartyCopy::Mon& m = *it->second;
        const int species = int(u16(ram, o + BM_SPECIES)), maxHp = int(u16(ram, o + BM_MAX_HP)),
                  hp = int(u16(ram, o + BM_HP)), level = ram[o + BM_LEVEL];
        if (species != int(u16(m.dec.data(), 0x08)) || maxHp < 1 || maxHp > 999 || hp > maxHp || level < 1 || level > 100)
            continue;
        // Zwei Sätze (Server und Client), bisher immer gleich – der erste gilt
        if (std::none_of(out.begin(), out.end(), [&](const BattleMonStats& s) { return s.key == m.key; }))
            out.push_back({m.key, hp, maxHp, level});
    }
    return out;
}

} // namespace b2w2
} // namespace nuzlocke
