// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// RAM-Dump eines 3DS-Spiels (ORAS-Forschung). Anders als beim DS (ein Block Main-RAM, 4 MB ab 0x02000000) besteht
// der Speicher eines 3DS-Spiels aus verstreuten Bereichen mit virtuellen Adressen: Code/Daten ab 0x00100000, Heap ab
// 0x08000000, Linear-Heap ab 0x14000000 bzw. 0x30000000, Stack, geteilter Speicher … Die Datei behält die Adressen,
// damit man Zeigern im Dump folgen kann.
//
// Dateiformat (Little Endian):
//   0x00  "PH3DSRAM"
//   0x08  u32 Version (1)
//   0x0C  u32 Anzahl Bereiche
//   0x10  u64 Title-ID des Spiels (OR 0x000400000011C400, AS 0x000400000011C500)
//   0x18  i64 Zeitpunkt (Unix-ms)
//   0x20  je Bereich 16 Byte: u32 Adresse, u32 Größe, u8 Art (MemoryState wie svcQueryMemory), u8 Rechte (1 r, 2 w,
//         4 x), 6 Byte 0
//   danach die Inhalte aller Bereiche hintereinander, in derselben Reihenfolge.
//
// Geschrieben vom Azahar-Fork (src/pokehub3ds), gelesen von Tests (nuzlocke_check dump3ds). Kein Qt, kein Emulator.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nuzlocke::ram3ds {

struct Region
{
    uint32_t base = 0;            // virtuelle Adresse im Spielprozess
    uint8_t state = 0;            // MemoryState (stateName)
    uint8_t perms = 0;            // 1 lesen, 2 schreiben, 4 ausführen
    std::vector<uint8_t> data;    // Inhalt, Größe = Größe des Bereichs

    uint32_t size() const { return uint32_t(data.size()); }
};

struct Dump
{
    uint64_t titleId = 0;
    int64_t unixMs = 0;
    std::vector<Region> regions;  // aufsteigend nach Adresse

    // len Byte ab vaddr, wenn sie ganz in einem Bereich liegen – sonst nullptr
    const uint8_t* at(uint32_t vaddr, uint32_t len = 1) const;
    uint64_t totalBytes() const;
};

// Name der Speicherart wie in svcQueryMemory („Code“, „Private“ = Heap, „Continuous“ = Linear-Heap …)
const char* stateName(uint8_t state);

// Heap des Spiels (ORAS Phase 4, CLAUDE.md 8.6): ab 0x08000000 lückenlos (Private + Locked), bei ORAS 0xDF0000 Byte.
// Darin liegt alles, was PokéHub braucht (Spielstand, Team, Kampf). Die Spielmodule bekommen ihn als einen Block wie
// den DS-Main-RAM: ram[0] = HEAP_BASE.
constexpr uint32_t HEAP_BASE = 0x08000000;
// Heap aus einem Dump am Stück (alle lückenlos aufeinanderfolgenden Bereiche ab HEAP_BASE); leer = kein Heap im Dump
std::vector<uint8_t> heapImage(const Dump& dump);

// Pfade in UTF-8. Bei Fehlern false und (falls gewünscht) eine Meldung auf Deutsch.
bool write(const std::string& path, const Dump& dump, std::string* error = nullptr);
bool read(const std::string& path, Dump& out, std::string* error = nullptr);

} // namespace nuzlocke::ram3ds
