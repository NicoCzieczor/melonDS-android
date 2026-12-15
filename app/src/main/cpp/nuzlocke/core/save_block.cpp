// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/save_block.h"
#include "nuzlocke/core/game_data.h"

#include <algorithm>
#include <cstring>

namespace nuzlocke {

namespace {

inline uint32_t u16(const uint8_t* b, size_t o) { return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8); }
inline uint32_t u32(const uint8_t* b, size_t o)
{
    return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8) | (uint32_t(b[o + 2]) << 16) | (uint32_t(b[o + 3]) << 24);
}

// 0 = c1 neuer, 1 = c2 neuer, 2 = gleich (wie compareCounters in pt-save.js, mit Überlauf-Sonderfall)
int compareCounters(uint32_t c1, uint32_t c2)
{
    if (c1 == 0xFFFFFFFFu && c2 != 0xFFFFFFFEu) return 1;
    if (c2 == 0xFFFFFFFFu && c1 != 0xFFFFFFFEu) return 0;
    if (c1 > c2) return 0;
    if (c1 < c2) return 1;
    return 2;
}

bool blockValid(const uint8_t* b, size_t start, size_t length)
{
    return crc16Gen4(b + start, length - pt::FOOTER_SIZE) == u16(b, start + length - 2);
}

struct Pick { size_t offset; bool valid, fallback; };

Pick pickBlock(const uint8_t* b, size_t begin, size_t length)
{
    const size_t f1 = begin + length - 0x14, f2 = f1 + pt::PARTITION;
    int r = compareCounters(u32(b, f1), u32(b, f2));
    if (r == 2)
        r = compareCounters(u32(b, f1 + 4), u32(b, f2 + 4)) == 1 ? 1 : 0;
    const size_t off = (r == 0 ? 0 : pt::PARTITION) + begin;
    const size_t other = (r == 0 ? pt::PARTITION : 0) + begin;
    const bool ok = blockValid(b, off, length);
    if (!ok && blockValid(b, other, length))
        return {other, true, true};
    return {off, ok, false};
}

bool footerValid(const uint8_t* b, size_t base)
{
    const size_t end = base + pt::GENERAL_SIZE;
    const uint32_t magic = u32(b, end - 0x8);
    return u32(b, end - 0xC) == pt::GENERAL_SIZE && (magic == pt::MAGIC_INTL || magic == pt::MAGIC_KOR);
}

} // namespace

uint16_t crc16Gen4(const uint8_t* b, size_t len)
{
    uint32_t top = 0xFF, bot = 0xFF;
    for (size_t i = 0; i < len; i++)
    {
        uint32_t x = b[i] ^ top;
        x ^= (x >> 4);
        top = (bot ^ (x >> 3) ^ (x << 4)) & 0xFF;
        bot = (x ^ (x << 5)) & 0xFF;
    }
    return uint16_t((top << 8) | bot);
}

PlayTime readPlayTime(const uint8_t* general)
{
    const uint8_t* t = general + pt::TRAINER + pt::PLAY_TIME;
    return {int(u16(t, 0)), t[2], t[3]};
}

PlayerLocation readPlayerLocation(const uint8_t* g)
{
    const uint8_t* l = g + pt::PLAYER_LOCATION;
    const auto i32 = [&](size_t o) { return int32_t(u32(l, o)); };
    PlayerLocation out;
    const int32_t map = i32(0);
    if (map >= 0 && map < pt::MAP_COUNT_MAX)
    {
        out.map = map;
        out.x = i32(8);
        out.z = i32(12);
    }
    return out;
}

TrainerInfo readTrainer(const GameData& data, const uint8_t* g)
{
    const uint8_t* t = g + pt::TRAINER;
    TrainerInfo tr;
    tr.name = decodeGen4String(data, t, 16);
    tr.tid = int(u16(t, 0x10));
    tr.sid = int(u16(t, 0x12));
    tr.money = u32(t, 0x14);
    tr.gender = t[0x18];
    tr.language = t[0x19];
    for (int i = 0; i < 8; i++)
    {
        tr.badges[i] = ((t[0x1A] >> i) & 1) != 0;
        tr.badgeCount += tr.badges[i];
    }
    tr.gameClear = (t[0x1D] & 1) != 0;
    tr.nationalDex = (t[0x1D] & 2) != 0;
    tr.coins = int(u16(t, 0x20));
    tr.playTime = readPlayTime(g);
    tr.rival = decodeGen4String(data, g + pt::RIVAL, pt::RIVAL_BYTES);
    return tr;
}

int readVar(const uint8_t* g, int nr)
{
    const int i = nr - pt::VAR_FIRST;
    return i >= 0 && i < pt::VAR_COUNT ? int(u16(g, pt::VARS + size_t(i) * 2)) : 0;
}

bool readFlag(const uint8_t* g, int nr)
{
    return nr >= 0 && nr < pt::FLAG_COUNT && ((g[pt::FLAGS + size_t(nr / 8)] >> (nr % 8)) & 1) != 0;
}

bool trainerDefeated(const uint8_t* g, int trainerId)
{
    return trainerId > 0 && readFlag(g, pt::TRAINER_FLAGS + trainerId);
}

std::vector<bool> readFightsDone(const GameData& data, const uint8_t* g, const TrainerInfo& trainer, int partyCount)
{
    return fightsDoneFrom(data, trainer, partyCount, [g](int nr) { return readVar(g, nr); },
                          [g](int nr) { return readFlag(g, nr); });
}

std::vector<bool> fightsDoneFrom(const GameData& data, const TrainerInfo& trainer, int partyCount,
                                 const std::function<int(int)>& var, const std::function<bool(int)>& flag)
{
    std::vector<bool> done(data.fights.size(), false);
    size_t upTo = 0;   // bis hier (ausschließlich) ist eine Arena geschafft
    for (size_t i = 0; i < data.fights.size(); i++)
    {
        const StoryMarker& m = data.fights[i].done;
        switch (m.kind)
        {
        case StoryMarker::Party: done[i] = partyCount > 0; break;
        case StoryMarker::Badge:
            done[i] = m.id >= 0 && m.id < 8 && trainer.badges[size_t(m.id)];
            if (done[i]) upTo = i + 1;
            break;
        case StoryMarker::Var: done[i] = var(m.id) >= m.min; break;
        case StoryMarker::Flag: done[i] = flag(m.id); break;
        case StoryMarker::None: break;
        }
    }
    for (size_t i = 0; i < data.fights.size(); i++)
    {
        // ohne eigenen Marker (heute keiner mehr – Platin und S2/W2 haben alle einen): geschafft, wenn eine spätere
        // Arena geschafft ist
        if (data.fights[i].done.kind == StoryMarker::None && i < upTo)
            done[i] = true;
        // Champ-Titel: alles geschafft (Top-Vier-Flags löscht das Spiel beim Betreten des Liga-Centers wieder)
        done[i] = done[i] || trainer.gameClear;
    }
    return done;
}

std::vector<size_t> storyMarkerBytes(const GameData& data)
{
    std::vector<size_t> out;
    for (const Fight& f : data.fights)
    {
        const StoryMarker& m = f.done;
        const int i = m.id - pt::VAR_FIRST;
        if (m.kind == StoryMarker::Var && i >= 0 && i < pt::VAR_COUNT)
        {
            out.push_back(pt::VARS + size_t(i) * 2);
            out.push_back(pt::VARS + size_t(i) * 2 + 1);
        }
        else if (m.kind == StoryMarker::Flag && m.id >= 0 && m.id < pt::FLAG_COUNT)
            out.push_back(pt::FLAGS + size_t(m.id / 8));
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::vector<size_t> watchedGeneralBytes(const GameData& data)
{
    std::vector<size_t> out = storyMarkerBytes(data);
    for (size_t i = 0; i < 4; i++)
        out.push_back(pt::PLAYER_LOCATION + i);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

SaveContents readSaveBlocks(const GameData& data, const uint8_t* g, const uint8_t* s)
{
    SaveContents out;
    out.game = "platinum";
    out.trainer = readTrainer(data, g);
    const int count = std::min<int>(g[pt::PARTY_COUNT], 6);
    out.fightsDone = readFightsDone(data, g, out.trainer, count);
    out.map = readPlayerLocation(g).map;

    Pk4Status st;
    for (int p = 0; p < count; p++)
    {
        auto m = readPokemon(data, g + pt::PARTY + p * PK4_PARTY_SIZE, PK4_PARTY_SIZE, &st);
        if (m) out.party.push_back(std::move(*m));
        else if (st == Pk4Status::BadChecksum) out.badSlots.push_back({BadSlot::Party, -1, p});
    }

    for (int dc = 0; dc < 2; dc++)
    {
        const uint8_t* at = g + pt::DAYCARE + dc * PK4_PARTY_SIZE;
        auto m = readPokemon(data, at, PK4_BOX_SIZE, &st);
        if (!m)
        {
            if (st == Pk4Status::BadChecksum) out.badSlots.push_back({BadSlot::Daycare, -1, dc});
            continue;
        }
        DaycareMon d;
        d.gainedExp = u32(at, PK4_PARTY_SIZE - 4);
        d.levelNow = levelFromExp(data, m->growth, m->exp + d.gainedExp);
        d.mon = std::move(*m);
        out.daycare.push_back(std::move(d));
    }

    if (s)
    {
        out.currentBox = s[pt::CURRENT_BOX];
        out.boxes.resize(pt::BOX_COUNT);
        for (int b = 0; b < pt::BOX_COUNT; b++)
        {
            BoxInfo& box = out.boxes[b];
            box.name = decodeGen4String(data, s + pt::BOX_NAMES + b * 40, 40);
            box.wallpaper = s[pt::WALLPAPERS + b];
            for (int sl = 0; sl < pt::BOX_SLOTS; sl++)
            {
                const uint8_t* at = s + pt::BOXES + (b * pt::BOX_SLOTS + sl) * PK4_BOX_SIZE;
                box.mons[sl] = readPokemon(data, at, PK4_BOX_SIZE, &st);
                if (st == Pk4Status::BadChecksum) out.badSlots.push_back({BadSlot::Box, b, sl});
            }
        }
    }
    return out;
}

std::optional<SaveFileBlocks> findSaveFileBlocks(const uint8_t* data, size_t size)
{
    // Formate wie normalize() in pt-save.js: Action Replay DS hat 0xA4 Byte Kopf; sonst gelten die ersten 512 KB
    // (rohe .sav, DeSmuME .dsv mit Anhang hinten, 1-MB-Dumps)
    const uint8_t* b = data;
    if (size == pt::SAVE_RAW_SIZE + 0xA4)
        b = data + 0xA4;
    else if (size < pt::SAVE_RAW_SIZE)
        return std::nullopt;

    if (!footerValid(b, pt::PARTITION) && !footerValid(b, 0))
        return std::nullopt;

    const Pick gen = pickBlock(b, 0, pt::GENERAL_SIZE);
    const Pick sto = pickBlock(b, pt::STORAGE_OFFSET, pt::STORAGE_SIZE);
    SaveFileBlocks r;
    r.general = size_t(b - data) + gen.offset;
    r.storage = size_t(b - data) + sto.offset;
    r.generalValid = gen.valid;
    r.storageValid = sto.valid;
    r.fallback = gen.fallback || sto.fallback;
    return r;
}

} // namespace nuzlocke
