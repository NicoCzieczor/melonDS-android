// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Spielstand Omega Rubin / Alpha Saphir lesen (ORAS Phase 3). Layout nach PKHeX (SAV6AO, SaveBlockAccessor6AO,
// Substructures/Gen6), Port von Hub SaveViewer/oras-save.js (dort an einem echten Citra-Spielstand geprüft).
//
// Die Datei „main“ (0x76000 Byte) hat genau EINE Kopie – keine zwei Hälften wie beim DS. 58 Blöcke liegen
// hintereinander, je auf 0x200 ausgerichtet; in den letzten 0x200 Byte steht ab 0x10 „BEEF“ und dahinter je Block
// u32 Länge, u16 Nummer, u16 CRC16 (gleiche CRC wie Gen 4). Alle Stellen unten sind absolut in der Datei.
//
// Wo der Spielstand im RAM liegt, klärt Phase 4 (RAM-Forschung) – readSaveORAS liest jeden Puffer in Datei-Layout.
//
// Kein Qt, kein Emulator.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "nuzlocke/core/save_block.h"

namespace nuzlocke {

class GameData;

namespace oras {
constexpr size_t SAVE_SIZE = 0x76000;
constexpr size_t BLOCK_TABLE = SAVE_SIZE - 0x200;            // Verzeichnis
constexpr size_t BLOCK_MAGIC = BLOCK_TABLE + 0x10;           // u32 „BEEF“
constexpr uint32_t BEEF = 0x42454546;
constexpr size_t BLOCK_ENTRIES = BLOCK_TABLE + 0x14;         // je 8 Byte: u32 Länge, u16 Nummer, u16 CRC16
constexpr int BLOCK_COUNT = 58;

// Blöcke (PKHeX SaveBlockAccessor6AO, Nummer in Klammern)
constexpr size_t SITUATION = 0x01400;     // (4) Ort beim Speichern: u16 Zone @+2 (PKHeX Situation6.M)
constexpr size_t PLAY_TIME = 0x01800;     // (6) u16 Stunden, u8 Minuten, u8 Sekunden
constexpr size_t MISC = 0x04200;          // (11) Geld u32 @+8, Orden-Bits u8 @+0xC
constexpr size_t BOX_LAYOUT = 0x04400;    // (12) Boxnamen je 0x22 Byte, Hintergründe @+0x41E, aktuelle Box @+0x43F
constexpr size_t TRAINER = 0x14000;       // (17) MyStatus6
constexpr size_t PARTY = 0x14200;         // (18) 6 × 260 Byte, dahinter u8 Anzahl
constexpr size_t EVENT_WORK = 0x14A00;    // (19) Skript-Variablen und -Flags
constexpr size_t HALL_OF_FAME = 0x19E00;  // (36) Ruhmeshalle: erster Eintrag (u16 Art @+0 ≠ 0 = Champ geschafft)
constexpr size_t DAYCARE = 0x1BC00;       // (38) 2 Pensionen à 0x1F0: je 2 Plätze (u8 belegt, u32 EP @+4, PK6 @+8)
constexpr size_t BOXES = 0x33000;         // (56) 31 × 30 × 232 Byte, lückenlos

// im Trainer-Block (MyStatus6)
constexpr size_t TRAINER_TID = TRAINER + 0x00, TRAINER_SID = TRAINER + 0x02;
constexpr size_t TRAINER_GAME = TRAINER + 0x04;              // 26 Alpha Saphir, 27 Omega Rubin (wie PK6 0xDF)
constexpr size_t TRAINER_GENDER = TRAINER + 0x05;
constexpr size_t TRAINER_LANGUAGE = TRAINER + 0x2D;
constexpr size_t TRAINER_NAME = TRAINER + 0x48, TRAINER_NAME_BYTES = 0x1A;   // UTF-16, Ende 0
constexpr size_t PARTY_COUNT = PARTY + 6 * 260;
constexpr size_t MONEY = MISC + 0x08, BADGES = MISC + 0x0C;
constexpr size_t BOX_NAME_BYTES = 0x22;
constexpr size_t WALLPAPERS = BOX_LAYOUT + 0x41E;
constexpr size_t CURRENT_BOX = BOX_LAYOUT + 0x43F;
constexpr size_t PLAYER_ZONE = SITUATION + 0x02;
constexpr size_t DAYCARE_STRIDE = 0x1F0, DAYCARE_SLOT = 4 + 232 + 4;
constexpr int DAYCARE_SLOTS = 4;                              // 2 Pensionen × 2 (Route 117, Kampfresort)
constexpr int BOX_COUNT = 31, BOX_SLOTS = 30;

constexpr int VERSION_AS = 26, VERSION_OR = 27;
} // namespace oras

// Spielstand (mindestens SAVE_SIZE Byte, Datei-Layout) lesen. game = "oras", map = Zone beim Speichern.
SaveContents readSaveORAS(const GameData& data, const uint8_t* save);
TrainerInfo readTrainerORAS(const GameData& data, const uint8_t* save);
PlayTime readPlayTimeORAS(const uint8_t* save);

// Datei prüfen: Größe, „BEEF“ und die CRC jedes Blocks. nullopt = kein ORAS-Spielstand (falsche Größe oder kein
// Verzeichnis). Kaputte Blöcke werden gemeldet, gelesen wird trotzdem (wie der Hub).
struct OrasFile
{
    bool valid = false;               // alle Blöcke haben eine gültige CRC
    std::vector<int> badBlocks;       // Nummern wie oben in Klammern
};
std::optional<OrasFile> checkSaveFileORAS(const uint8_t* data, size_t size);

} // namespace nuzlocke
