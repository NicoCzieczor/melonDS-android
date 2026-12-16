// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
// Spielstand Omega Rubin / Alpha Saphir – siehe save_oras.h.

#include "nuzlocke/core/save_oras.h"
#include "nuzlocke/core/game_data.h"

#include <algorithm>

namespace nuzlocke {

namespace {

using namespace oras;

inline uint32_t u16(const uint8_t* b, size_t o) { return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8); }
inline uint32_t u32(const uint8_t* b, size_t o)
{
    return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8) | (uint32_t(b[o + 2]) << 16) | (uint32_t(b[o + 3]) << 24);
}

} // namespace

PlayTime readPlayTimeORAS(const uint8_t* s)
{
    return {int(u16(s, PLAY_TIME)), s[PLAY_TIME + 2], s[PLAY_TIME + 3]};
}

TrainerInfo readTrainerORAS(const GameData& data, const uint8_t* s)
{
    (void)data;
    TrainerInfo tr;
    tr.name = decodeGen6String(s + TRAINER_NAME, TRAINER_NAME_BYTES);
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
    tr.playTime = readPlayTimeORAS(s);
    // Erster Eintrag der Ruhmeshalle (PKHeX HallOfFame6 / Hub oras-save.js): Art != 0 = Champ geschafft
    tr.gameClear = u16(s, HALL_OF_FAME) != 0;
    // Rivale hängt in ORAS fest am Geschlecht des Spielers (0 = Junge → Maike, 1 = Mädchen → Brix)
    tr.rival = (tr.gender & 1) ? "Brix" : "Maike";
    return tr;
}

SaveContents readSaveORAS(const GameData& data, const uint8_t* s)
{
    SaveContents out;
    out.game = "oras";
    out.trainer = readTrainerORAS(data, s);
    out.map = int(u16(s, PLAYER_ZONE));

    Pk4Status st;
    const int count = std::min<int>(s[PARTY_COUNT], 6);
    for (int p = 0; p < count; p++)
    {
        auto m = readPokemon(data, s + PARTY + size_t(p) * PK6_PARTY_SIZE, PK6_PARTY_SIZE, &st);
        if (m) out.party.push_back(std::move(*m));
        else if (st == Pk4Status::BadChecksum) out.badSlots.push_back({BadSlot::Party, -1, p});
    }

    for (int dc = 0; dc < DAYCARE_SLOTS; dc++)
    {
        const uint8_t* slot = s + DAYCARE + size_t(dc >> 1) * DAYCARE_STRIDE + size_t(dc & 1) * DAYCARE_SLOT;
        if (slot[0] != 1)   // nicht belegt (PKHeX Daycare6AO.IsDaycareOccupied)
            continue;
        auto m = readPokemon(data, slot + 8, PK6_BOX_SIZE, &st);
        if (!m)
        {
            if (st == Pk4Status::BadChecksum) out.badSlots.push_back({BadSlot::Daycare, -1, dc});
            continue;
        }
        DaycareMon d;
        d.gainedExp = u32(slot, 4);
        d.levelNow = levelFromExp(data, m->growth, m->exp + d.gainedExp);
        d.mon = std::move(*m);
        out.daycare.push_back(std::move(d));
    }

    // Story-Kämpfe: über Orden und Ruhmeshalle (kein ORAS-Decomp)
    out.fightsDone = fightsDoneByBadges(data, out.trainer.badges, out.trainer.gameClear);

    out.currentBox = s[CURRENT_BOX];
    out.boxes.resize(BOX_COUNT);
    for (int b = 0; b < BOX_COUNT; b++)
    {
        BoxInfo& box = out.boxes[size_t(b)];
        box.name = decodeGen6String(s + BOX_LAYOUT + size_t(b) * BOX_NAME_BYTES, BOX_NAME_BYTES);
        box.wallpaper = s[WALLPAPERS + size_t(b)];
        for (int sl = 0; sl < BOX_SLOTS; sl++)
        {
            const uint8_t* at = s + BOXES + (size_t(b) * BOX_SLOTS + size_t(sl)) * PK6_BOX_SIZE;
            box.mons[size_t(sl)] = readPokemon(data, at, PK6_BOX_SIZE, &st);
            if (st == Pk4Status::BadChecksum) out.badSlots.push_back({BadSlot::Box, b, sl});
        }
    }
    return out;
}

std::optional<OrasFile> checkSaveFileORAS(const uint8_t* data, size_t size)
{
    if (size != SAVE_SIZE || u32(data, BLOCK_MAGIC) != BEEF)
        return std::nullopt;
    OrasFile f;
    size_t pos = 0;
    for (int i = 0; i < BLOCK_COUNT; i++)
    {
        const size_t e = BLOCK_ENTRIES + size_t(i) * 8;
        const size_t len = u32(data, e);
        if (!len || pos + len > BLOCK_TABLE)
        {
            f.badBlocks.push_back(i);   // Verzeichnis passt nicht – ab hier lässt sich nichts mehr zuordnen
            break;
        }
        if (crc16Gen4(data + pos, len) != u16(data, e + 6))
            f.badBlocks.push_back(int(u16(data, e + 4)));
        pos = (pos + len + 0x1FF) / 0x200 * 0x200;
    }
    f.valid = f.badBlocks.empty();
    return f;
}

} // namespace nuzlocke
