// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/nds_rom.h"

#include <functional>

namespace nuzlocke {

namespace {

uint16_t u16(const uint8_t* b, size_t o) { return uint16_t(b[o] | (b[o + 1] << 8)); }
uint32_t u32(const uint8_t* b, size_t o) { return uint32_t(b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (uint32_t(b[o + 3]) << 24)); }

constexpr int MAX_ENTRIES = 50000;   // Grenze gegen kaputte Verzeichnisbäume

} // namespace

NdsRom::NdsRom(const uint8_t* data, size_t size) : rom(data), len(size)
{
    if (!rom || len < 0x200)
        return;
    const uint32_t fntOff = u32(rom, 0x40), fntSize = u32(rom, 0x44);
    const uint32_t fatOff = u32(rom, 0x48), fatSize = u32(rom, 0x4C);
    if (size_t(fntOff) + fntSize > len || size_t(fatOff) + fatSize > len || fntSize < 8)
        return;

    int budget = MAX_ENTRIES;
    bool broken = false;
    std::function<void(uint16_t, const std::string&, int)> walk = [&](uint16_t dir, const std::string& prefix, int depth) {
        if (depth > 16 || broken)
            return;
        const size_t e = size_t(dir & 0xFFF) * 8;
        if (e + 8 > fntSize) { broken = true; return; }
        size_t o = u32(rom, fntOff + e);
        uint16_t fid = u16(rom, fntOff + e + 4);
        for (;;)
        {
            if (--budget < 0 || o >= fntSize) { broken = true; return; }
            const uint8_t l = rom[fntOff + o++];
            if (!l)
                break;
            const size_t n = l & 0x7F;
            if (o + n > fntSize) { broken = true; return; }
            const std::string name(reinterpret_cast<const char*>(rom + fntOff + o), n);
            o += n;
            if (l & 0x80)
            {
                if (o + 2 > fntSize) { broken = true; return; }
                const uint16_t sub = u16(rom, fntOff + o);
                o += 2;
                walk(sub, prefix + name + "/", depth + 1);
            }
            else
                ids[prefix + name] = fid++;
        }
    };
    walk(0xF000, "", 0);
    ok = !broken && !ids.empty();
}

std::string NdsRom::gameCode() const
{
    return rom && len >= 0x10 ? std::string(reinterpret_cast<const char*>(rom + 0xC), 4) : std::string();
}

ByteView NdsRom::file(const std::string& path) const
{
    auto it = ids.find(path);
    if (!ok || it == ids.end())
        return {};
    const uint32_t fatOff = u32(rom, 0x48), fatSize = u32(rom, 0x4C);
    const size_t e = size_t(it->second) * 8;
    if (e + 8 > fatSize)
        return {};
    const uint32_t start = u32(rom, fatOff + e), end = u32(rom, fatOff + e + 4);
    if (end < start || end > len)
        return {};
    return {rom + start, size_t(end - start)};
}

std::vector<ByteView> narcMembers(ByteView narc)
{
    const uint8_t* b = narc.data;
    const size_t n = narc.size;
    if (!b || n < 28 || b[0] != 'N' || b[1] != 'A' || b[2] != 'R' || b[3] != 'C')
        return {};
    size_t off = 16;
    const uint32_t btaf = u32(b, off + 4);
    const uint16_t count = u16(b, off + 8);
    if (btaf < 12 || off + btaf > n || count > (btaf - 12) / 8)
        return {};
    std::vector<std::pair<uint32_t, uint32_t>> list;
    for (int i = 0; i < count; i++)
        list.emplace_back(u32(b, off + 12 + i * 8), u32(b, off + 16 + i * 8));
    off += btaf;
    if (off + 8 > n)
        return {};
    off += u32(b, off + 4);
    const size_t data = off + 8;
    if (data > n)
        return {};
    std::vector<ByteView> out;
    for (const auto& [s, e] : list)
    {
        if (s > e || data + e > n)
            return {};
        out.push_back({b + data + s, size_t(e - s)});
    }
    return out;
}

} // namespace nuzlocke
