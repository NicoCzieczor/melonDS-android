// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/ram3ds.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace nuzlocke::ram3ds {

namespace {

constexpr char kMagic[8] = {'P', 'H', '3', 'D', 'S', 'R', 'A', 'M'};
constexpr uint32_t kVersion = 1;
constexpr size_t kHeaderSize = 0x20;
constexpr size_t kEntrySize = 16;

void put32(uint8_t* p, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        p[i] = uint8_t(v >> (8 * i));
}

void put64(uint8_t* p, uint64_t v)
{
    for (int i = 0; i < 8; i++)
        p[i] = uint8_t(v >> (8 * i));
}

uint32_t get32(const uint8_t* p)
{
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

uint64_t get64(const uint8_t* p)
{
    return uint64_t(get32(p)) | uint64_t(get32(p + 4)) << 32;
}

bool fail(std::string* error, const std::string& text)
{
    if (error)
        *error = text;
    return false;
}

} // namespace

const uint8_t* Dump::at(uint32_t vaddr, uint32_t len) const
{
    // Bereiche sind nach Adresse sortiert → den letzten mit base <= vaddr suchen
    auto it = std::upper_bound(regions.begin(), regions.end(), vaddr,
                               [](uint32_t a, const Region& r) { return a < r.base; });
    if (it == regions.begin())
        return nullptr;
    --it;
    const uint64_t offset = uint64_t(vaddr) - it->base;
    if (offset + len > it->data.size())
        return nullptr;
    return it->data.data() + offset;
}

uint64_t Dump::totalBytes() const
{
    uint64_t sum = 0;
    for (const Region& r : regions)
        sum += r.data.size();
    return sum;
}

std::vector<uint8_t> heapImage(const Dump& dump)
{
    std::vector<uint8_t> out;
    uint32_t next = HEAP_BASE;
    for (const Region& r : dump.regions)   // aufsteigend nach Adresse
    {
        if (r.base + r.size() <= HEAP_BASE)
            continue;
        if (r.base != next)
            break;
        out.insert(out.end(), r.data.begin(), r.data.end());
        next = r.base + r.size();
    }
    return out;
}

const char* stateName(uint8_t state)
{
    static const char* const names[] = {"Free",   "Reserved",   "IO",      "Static", "Code",      "Private",
                                        "Shared", "Continuous", "Aliased", "Alias",  "AliasCode", "Locked"};
    return state < sizeof(names) / sizeof(names[0]) ? names[state] : "?";
}

bool write(const std::string& path, const Dump& dump, std::string* error)
{
    std::vector<uint8_t> head(kHeaderSize + kEntrySize * dump.regions.size(), 0);
    std::memcpy(head.data(), kMagic, sizeof(kMagic));
    put32(&head[0x08], kVersion);
    put32(&head[0x0C], uint32_t(dump.regions.size()));
    put64(&head[0x10], dump.titleId);
    put64(&head[0x18], uint64_t(dump.unixMs));
    for (size_t i = 0; i < dump.regions.size(); i++)
    {
        uint8_t* e = &head[kHeaderSize + kEntrySize * i];
        put32(e, dump.regions[i].base);
        put32(e + 4, dump.regions[i].size());
        e[8] = dump.regions[i].state;
        e[9] = dump.regions[i].perms;
    }

    const std::filesystem::path file = std::filesystem::u8path(path);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out)
        return fail(error, "Datei lässt sich nicht anlegen: " + path);
    out.write(reinterpret_cast<const char*>(head.data()), std::streamsize(head.size()));
    for (const Region& r : dump.regions)
        out.write(reinterpret_cast<const char*>(r.data.data()), std::streamsize(r.data.size()));
    out.close();
    if (!out)
    {
        std::error_code ec;
        std::filesystem::remove(file, ec);   // halbe Dateien nicht liegen lassen
        return fail(error, "Schreiben fehlgeschlagen (Platte voll?): " + path);
    }
    return true;
}

bool read(const std::string& path, Dump& out, std::string* error)
{
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    if (!in)
        return fail(error, "Datei nicht lesbar: " + path);

    uint8_t head[kHeaderSize];
    if (!in.read(reinterpret_cast<char*>(head), kHeaderSize) || std::memcmp(head, kMagic, sizeof(kMagic)) != 0)
        return fail(error, "Kein 3DS-RAM-Dump (Kennung PH3DSRAM fehlt): " + path);
    if (get32(head + 0x08) != kVersion)
        return fail(error, "Unbekannte Dump-Version " + std::to_string(get32(head + 0x08)));
    const uint32_t count = get32(head + 0x0C);
    if (count > 100000)
        return fail(error, "Bereichsliste unplausibel lang (" + std::to_string(count) + ")");

    Dump dump;
    dump.titleId = get64(head + 0x10);
    dump.unixMs = int64_t(get64(head + 0x18));
    std::vector<uint8_t> list(size_t(count) * kEntrySize);
    if (!in.read(reinterpret_cast<char*>(list.data()), std::streamsize(list.size())))
        return fail(error, "Bereichsliste abgeschnitten");
    dump.regions.resize(count);
    for (uint32_t i = 0; i < count; i++)
    {
        const uint8_t* e = &list[size_t(i) * kEntrySize];
        Region& r = dump.regions[i];
        r.base = get32(e);
        r.state = e[8];
        r.perms = e[9];
        r.data.resize(get32(e + 4));
        if (!in.read(reinterpret_cast<char*>(r.data.data()), std::streamsize(r.data.size())))
            return fail(error, "Inhalt abgeschnitten (Bereich " + std::to_string(i) + ")");
    }
    std::sort(dump.regions.begin(), dump.regions.end(),
              [](const Region& a, const Region& b) { return a.base < b.base; });
    out = std::move(dump);
    return true;
}

} // namespace nuzlocke::ram3ds
