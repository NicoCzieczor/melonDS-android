// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Dateien aus einer DS-ROM lesen (NitroFS: Namen-Tabelle FNT + Positions-Tabelle FAT) und NARC-Archive zerlegen.
// Nur lesen, nichts kopieren: Ergebnisse zeigen in den übergebenen Speicher (der muss so lange leben).
// Wie Hub Bosse/rando.js (readFs, narc), mit Grenzen gegen kaputte ROMs.

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace nuzlocke {

struct ByteView
{
    const uint8_t* data = nullptr;
    size_t size = 0;
    bool empty() const { return !data || !size; }
};

class NdsRom
{
public:
    NdsRom(const uint8_t* data, size_t size);

    bool valid() const { return ok; }
    std::string gameCode() const;               // „CPUD“
    ByteView file(const std::string& path) const;   // leer, wenn es die Datei nicht gibt

private:
    const uint8_t* rom;
    size_t len;
    bool ok = false;
    std::map<std::string, uint16_t> ids;
};

// Teile eines NARC-Archivs; leer bei kaputter Datei
std::vector<ByteView> narcMembers(ByteView narc);

} // namespace nuzlocke
