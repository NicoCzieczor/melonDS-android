// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
// Spielstand Schwarz 2 / Weiß 2 – siehe save_b2w2.h.

#include "nuzlocke/core/save_b2w2.h"
#include "nuzlocke/core/game_data.h"

#include <algorithm>
#include <cstring>

namespace nuzlocke {

namespace {

using namespace b2w2;

inline uint32_t u16(const uint8_t* b, size_t o) { return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8); }
inline uint32_t u32(const uint8_t* b, size_t o)
{
    return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8) | (uint32_t(b[o + 2]) << 16) | (uint32_t(b[o + 3]) << 24);
}

// Blöcke, die readSaveB2W2 liest – nur sie müssen beim Zusammensetzen stimmen (das Spiel prüft alle 73; ein kaputter
// Musical-Block soll uns aber nicht den Spielstand nehmen)
std::vector<Block> usedBlocks()
{
    std::vector<Block> out = {BOX_LAYOUT, PARTY, TRAINER, PLAYER, EVENT_WORK, DAYCARE, GAME_INFO, RIVAL_BLOCK};
    for (int b = 0; b < BOX_COUNT; b++)
        out.push_back({BOX_FIRST.index + b, BOX_FIRST.offset + size_t(b) * BOX_STRIDE, BOX_FIRST.size});
    return out;
}

// Fußzeile einer Kopie wie SaveData_CheckFooter im Decomp: 0 = stimmt, 1 = nur die CRC der Tabelle falsch, 2 = keine
int footerCheck(const uint8_t* c)
{
    if (u32(c, FOOTER + 4) != DATA_SIZE || u32(c, FOOTER + 8) != MAGIC)
        return 2;
    return crc16Gen4(c + CRC_TABLE, CRC_TABLE_SIZE) == u16(c, FOOTER + 14) ? 0 : 1;
}

} // namespace

PlayTime readPlayTimeB2W2(const uint8_t* s)
{
    return {int(u16(s, PLAY_TIME)), s[PLAY_TIME + 2], s[PLAY_TIME + 3]};
}

TrainerInfo readTrainerB2W2(const GameData& data, const uint8_t* s)
{
    (void)data;
    TrainerInfo tr;
    tr.name = decodeGen5String(s + TRAINER_NAME, 16);
    tr.tid = int(u16(s, TRAINER_TID));
    tr.sid = int(u16(s, TRAINER_SID));
    tr.money = u32(s, MONEY);
    tr.gender = s[TRAINER_GENDER];
    tr.language = s[TRAINER_LANGUAGE];
    for (int i = 0; i < 8; i++)
    {
        tr.badges[size_t(i)] = ((s[BADGES] >> i) & 1) != 0;
        tr.badgeCount += tr.badges[size_t(i)];
    }
    tr.gameClear = readFlagB2W2(s, FLAG_GAME_CLEARED);   // nationalDex: noch nicht gebraucht
    tr.playTime = readPlayTimeB2W2(s);
    tr.rival = decodeGen5String(s + RIVAL, RIVAL_BYTES);
    return tr;
}

int readVarB2W2(const uint8_t* s, int nr)
{
    const int i = nr - EVENT_VAR_FIRST;
    return i >= 0 && i < EVENT_VAR_COUNT ? int(u16(s, EVENT_VARS + size_t(i) * 2)) : 0;
}

bool readFlagB2W2(const uint8_t* s, int nr)
{
    // Flag 0 gibt es nicht (Decomp EventWork_GetFlagBytePtr)
    return nr > 0 && nr < EVENT_FLAG_COUNT && ((s[EVENT_FLAGS + size_t(nr / 8)] >> (nr % 8)) & 1) != 0;
}

std::vector<size_t> storyMarkerBytesB2W2(const GameData& data)
{
    std::vector<size_t> out = {EVENT_FLAGS + size_t(FLAG_GAME_CLEARED / 8)};
    for (const Fight& f : data.fights)
    {
        const StoryMarker& m = f.done;
        const int i = m.id - EVENT_VAR_FIRST;
        if (m.kind == StoryMarker::Var && i >= 0 && i < EVENT_VAR_COUNT)
        {
            out.push_back(EVENT_VARS + size_t(i) * 2);
            out.push_back(EVENT_VARS + size_t(i) * 2 + 1);
        }
        else if (m.kind == StoryMarker::Flag && m.id > 0 && m.id < EVENT_FLAG_COUNT)
            out.push_back(EVENT_FLAGS + size_t(m.id / 8));
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

SaveContents readSaveB2W2(const GameData& data, const uint8_t* s)
{
    SaveContents out;
    out.game = "b2w2";
    out.trainer = readTrainerB2W2(data, s);
    const int zone = int(u16(s, PLAYER_ZONE));
    out.map = zone < ZONE_COUNT_MAX ? zone : -1;

    Pk4Status st;
    const int count = std::min<int>(s[PARTY_COUNT], 6);
    for (int p = 0; p < count; p++)
    {
        auto m = readPokemon(data, s + PARTY_MONS + size_t(p) * PK5_PARTY_SIZE, PK5_PARTY_SIZE, &st);
        if (m) out.party.push_back(std::move(*m));
        else if (st == Pk4Status::BadChecksum) out.badSlots.push_back({BadSlot::Party, -1, p});
    }

    for (int dc = 0; dc < 2; dc++)
    {
        const uint8_t* slot = s + DAYCARE.offset + size_t(dc) * DAYCARE_SLOT;
        if (u32(slot, 0) != 1)   // nicht belegt (wie PKHeX Daycare5.IsDaycareOccupied)
            continue;
        // Team-Format, aber wie bei Platin nur der Box-Teil: Level kommt aus den EP (+ gesammelte)
        auto m = readPokemon(data, slot + 4, PK4_BOX_SIZE, &st);
        if (!m)
        {
            if (st == Pk4Status::BadChecksum) out.badSlots.push_back({BadSlot::Daycare, -1, dc});
            continue;
        }
        DaycareMon d;
        d.gainedExp = u32(slot, 4 + PK5_PARTY_SIZE);
        d.levelNow = levelFromExp(data, m->growth, m->exp + d.gainedExp);
        d.mon = std::move(*m);
        out.daycare.push_back(std::move(d));
    }

    out.fightsDone = fightsDoneFrom(data, out.trainer, count, [s](int nr) { return readVarB2W2(s, nr); },
                                    [s](int nr) { return readFlagB2W2(s, nr); });

    out.currentBox = s[CURRENT_BOX];
    out.boxes.resize(BOX_COUNT);
    for (int b = 0; b < BOX_COUNT; b++)
    {
        BoxInfo& box = out.boxes[size_t(b)];
        box.name = decodeGen5String(s + BOX_NAMES + size_t(b) * BOX_NAME_STRIDE, BOX_NAME_BYTES);
        box.wallpaper = s[WALLPAPERS + size_t(b)];
        for (int sl = 0; sl < BOX_SLOTS; sl++)
        {
            const uint8_t* at = s + BOX_FIRST.offset + size_t(b) * BOX_STRIDE + size_t(sl) * PK4_BOX_SIZE;
            box.mons[size_t(sl)] = readPokemon(data, at, PK4_BOX_SIZE, &st);
            if (st == Pk4Status::BadChecksum) out.badSlots.push_back({BadSlot::Box, b, sl});
        }
    }
    return out;
}

std::optional<B2W2File> readSaveFileB2W2(const uint8_t* data, size_t size)
{
    // Formate wie bei Platin (findSaveFileBlocks): Action Replay DS hat 0xA4 Byte Kopf, sonst gelten die ersten 512 KB
    const uint8_t* b = data;
    if (size == SAVE_RAW_SIZE + 0xA4)
        b = data + 0xA4;
    else if (size < SAVE_RAW_SIZE)
        return std::nullopt;

    const uint8_t* copy[2] = {b, b + BACKUP};
    const int result[2] = {footerCheck(copy[0]), footerCheck(copy[1])};
    const uint32_t count[2] = {u32(copy[0], FOOTER), u32(copy[1], FOOTER)};
    if (result[0] != 0 && result[1] != 0)
        return std::nullopt;

    // Wie SaveData_LoadWithBackup: erst die Tabelle der neueren Kopie, dann die der anderen. Ein Block gilt aus einer
    // Kopie, wenn sein Anhang die CRC der Tabelle trägt, die Daten diese CRC ergeben und sein Spar-Zähler zu dem der
    // Tabellen-Kopie passt. Hauptkopie zuerst.
    const bool mainFirst = result[0] == 0 &&
                           ((count[0] == 0 && count[1] == 0xFFFFFFFFu) || count[0] >= count[1] || result[1] != 0);
    const int order[2] = {mainFirst ? 0 : 1, mainFirst ? 1 : 0};
    const std::vector<Block> blocks = usedBlocks();

    std::optional<B2W2File> best;
    for (int t : order)
    {
        if (result[t] != 0)
            continue;
        const uint8_t* table = copy[t] + CRC_TABLE;
        B2W2File f;
        f.save.assign(copy[t], copy[t] + AREA_SIZE);
        f.count = count[t];
        for (const Block& blk : blocks)
        {
            const size_t end = blk.offset + blk.size;
            const uint32_t want = u16(table, size_t(blk.index) * 2);
            const uint32_t tableCount = u16(copy[t], end);
            auto good = [&](int c) {
                return u16(copy[c], end + 2) == want && u16(copy[c], end) == tableCount &&
                       crc16Gen4(copy[c] + blk.offset, blk.size) == want;
            };
            const int src = good(0) ? 0 : good(1) ? 1 : -1;
            if (src < 0)
            {
                f.badBlocks.push_back(blk.index);
                continue;
            }
            if (src != t)
                std::memcpy(f.save.data() + blk.offset, copy[src] + blk.offset, blk.size + 4);
            f.fromBackup = f.fromBackup || src == 1;
        }
        f.valid = f.badBlocks.empty();
        if (f.valid)
            return f;
        if (!best)
            best = std::move(f);   // keine Tabelle passt ganz: die der neueren Kopie, kaputte Blöcke gemeldet
    }
    return best;
}

} // namespace nuzlocke
