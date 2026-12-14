// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Spielstand Schwarz 2 / Weiß 2 lesen (CLAUDE.md 15, S2/W2 Phase 3). Layout nach PKHeX (SAV5B2W2,
// SaveBlockAccessor5B2W2, Substructures/Gen5), Speicher-Logik nach dem Decomp fuddlesworth/pokebw2
// (gfl/save/save_backup_system.c, system/save_data/save_data_save_table.c).
//
// Anders als Platin gibt es kein General-/Storage-Paar, sondern EINEN Speicherbereich: 73 Blöcke an festen Stellen,
// hinter jedem 4 Byte (u16 Spar-Zähler des Blocks, u16 CRC16), am Ende eine Tabelle mit den CRCs aller Blöcke und die
// Fußzeile (u32 Spar-Zähler, u32 Größe 0x25FA4, u32 Magic, u16 frei, u16 CRC der Tabelle). CRC16 wie Gen 4.
// In der .sav steht der Bereich zweimal: Hauptkopie bei 0, Sicherung bei 0x26000. Das Spiel schreibt beide und nimmt
// beim Laden jeden Block aus einer Kopie, in der er stimmt – readSaveFileB2W2 macht es genauso.
//
// readSaveB2W2 bekommt den (zusammengesetzten) Bereich als Ganzes. Im RAM liegt er genauso am Stück (Phase 4, CLAUDE.md
// 8.5 „RAM“: SaveData→data), aber ohne laufende Spielzeit und Zone – die setzt das Spielmodul ein (game_b2w2.h).
//
// Kein Qt, kein melonDS.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "nuzlocke/core/save_block.h"

namespace nuzlocke {

class GameData;

namespace b2w2 {
// Datei
constexpr size_t SAVE_RAW_SIZE = 0x80000;      // 512 KB
constexpr size_t BACKUP = 0x26000;             // Sicherungskopie (Decomp SAVE_BACKUP_ADDR)
constexpr size_t AREA_SIZE = 0x26000;          // Platz je Kopie (Decomp SAVE_SIZE)
constexpr size_t DATA_SIZE = 0x25FA4;          // davon belegt: Blöcke + CRC-Tabelle + Fußzeile (steht in der Fußzeile)
constexpr size_t CRC_TABLE = 0x25F00;          // u16 je Block (Nummer = Index unten)
constexpr size_t CRC_TABLE_SIZE = 0x94;
constexpr size_t FOOTER = 0x25F94;             // u32 Zähler, u32 Größe, u32 Magic, u16 frei, u16 CRC über die Tabelle
constexpr uint32_t MAGIC = 0x31053527;         // Decomp SAVE_MAGIC

// Blöcke: Nummer (Index in der CRC-Tabelle), Anfang, Größe ohne die 4 Byte dahinter
struct Block
{
    int index;
    size_t offset, size;
};
constexpr Block BOX_LAYOUT{0, 0x00000, 0x3E0};   // aktuelle Box (u8 @0), 24 Namen, Hintergründe
constexpr Block BOX_FIRST{1, 0x00400, 0xFF0};     // Box n = Block 1 + n bei 0x400 + n × 0x1000, 30 × 136 Byte
constexpr Block PARTY{26, 0x18E00, 0x534};        // u32 Kapazität (6), u32 Anzahl, 6 × 220 Byte
constexpr Block TRAINER{27, 0x19400, 0xB0};       // Name, ID, Sprache, Edition, Geschlecht, Spielzeit
constexpr Block PLAYER{28, 0x19500, 0xA8};        // Ort beim Speichern (Decomp PlayerSave), Rückkehr-Orte, Zähler
constexpr Block EVENT_WORK{45, 0x1FF00, 0x4E0};   // Skript-Variablen und -Flags (Decomp struct EventWork)
constexpr Block DAYCARE{50, 0x20D00, 0x1D4};      // 2 × (u32 belegt, 220 Byte Pokémon, u32 gesammelte EP)
constexpr Block GAME_INFO{52, 0x21100, 0xF0};     // Geld (u32 @0), Orden (Bits @4)
constexpr Block RIVAL_BLOCK{66, 0x23B00, 0xFC};   // Name des Rivalen @0xA4
constexpr int BOX_COUNT = 24, BOX_SLOTS = 30;
constexpr size_t BOX_STRIDE = 0x1000;

// im Bereich (absolute Stellen)
constexpr size_t CURRENT_BOX = BOX_LAYOUT.offset;
constexpr size_t BOX_NAMES = BOX_LAYOUT.offset + 4;           // je 0x28 Byte, davon 0x14 Text
constexpr size_t BOX_NAME_STRIDE = 0x28, BOX_NAME_BYTES = 0x14;
constexpr size_t WALLPAPERS = BOX_LAYOUT.offset + 0x3C4;
constexpr size_t PARTY_CAPACITY = PARTY.offset;
constexpr size_t PARTY_COUNT = PARTY.offset + 4;
constexpr size_t PARTY_MONS = PARTY.offset + 8;               // 6 × PK5_PARTY_SIZE
constexpr size_t TRAINER_NAME = TRAINER.offset + 0x04;        // 8 × u16 (UTF-16, Ende 0xFFFF)
constexpr size_t TRAINER_TID = TRAINER.offset + 0x14, TRAINER_SID = TRAINER.offset + 0x16;
constexpr size_t TRAINER_LANGUAGE = TRAINER.offset + 0x1E, TRAINER_GAME = TRAINER.offset + 0x1F;
constexpr size_t TRAINER_GENDER = TRAINER.offset + 0x21;
constexpr size_t PLAY_TIME = TRAINER.offset + 0x24;           // u16 Stunden, u8 Minuten, u8 Sekunden
// Zone, in der gespeichert wurde (PlayerSave.location.zoneId, u16; Decomp SaveControl_SavePlayerState). Nummer =
// pokebw2 generated/zones.txt (Zeile − 2), Ortsname über GameData::maps. Im RAM steht hier der Stand beim letzten
// Speichern – live ist die Zone nur in GameData (game_b2w2.h); der Locator setzt sie beim Herauskopieren ein.
constexpr size_t PLAYER_ZONE = PLAYER.offset + 0x80;
constexpr int ZONE_COUNT_MAX = 0x1000;                        // Nummern darüber = unbekannt
constexpr size_t DAYCARE_SLOT = 4 + PK5_PARTY_SIZE + 4;       // belegt, Pokémon (Team-Format), EP
constexpr size_t MONEY = GAME_INFO.offset, BADGES = GAME_INFO.offset + 4;
constexpr size_t RIVAL = RIVAL_BLOCK.offset + 0xA4, RIVAL_BYTES = 14;   // 7 Zeichen (PKHeX RivalNameTrash)
// Skript-Variablen und -Flags (Decomp include/system/game/game_event_work.h, PKHeX EventWork5B2W2): 431 × u16
// Variablen ab Nummer 0x4000 (EVENT_WORK_LOCAL_00), dahinter 3064 Flags als Bits (Flag 0 gibt es nicht). Liegt im RAM
// live im Spielstand (CLAUDE.md 8.5). Nummern aus pokebw2 generated/vars.txt bzw. flags.txt.
constexpr size_t EVENT_VARS = EVENT_WORK.offset;
constexpr int EVENT_VAR_FIRST = 0x4000, EVENT_VAR_COUNT = 431;
constexpr size_t EVENT_FLAGS = EVENT_WORK.offset + EVENT_VAR_COUNT * 2;  // 0x2025E
constexpr int EVENT_FLAG_COUNT = 3064;
constexpr int FLAG_GAME_CLEARED = 0x960;                       // EVENT_FLAG_GAME_CLEARED (nach der Ruhmeshalle)

constexpr int VERSION_WHITE2 = 22, VERSION_BLACK2 = 23;      // Edition im Trainer-Block (wie PK5 0x5F)
} // namespace b2w2

// Spielstand-Bereich (mindestens DATA_SIZE Byte, Anfang = Box-Block) lesen. game = "b2w2", map = PLAYER_ZONE.
SaveContents readSaveB2W2(const GameData& data, const uint8_t* save);
TrainerInfo readTrainerB2W2(const GameData& data, const uint8_t* save);
PlayTime readPlayTimeB2W2(const uint8_t* save);
// Skript-Variable (Nummer 0x4000 …) bzw. Flag; außerhalb des gespeicherten Bereichs 0 / false
int readVarB2W2(const uint8_t* save, int nr);
bool readFlagB2W2(const uint8_t* save, int nr);
// Bytes im Bereich, in denen die Story-Marker (Variablen/Flags, „Spiel durchgespielt“) stehen – für den Locator
std::vector<size_t> storyMarkerBytesB2W2(const GameData& data);

// .sav-Datei: Bereich aus Haupt- und Sicherungskopie zusammensetzen wie das Spiel beim Laden. Versteht rohe .sav
// (512 KB oder größer), DeSmuME .dsv und Action Replay (0xA4 Byte Kopf).
struct B2W2File
{
    std::vector<uint8_t> save;          // zusammengesetzter Bereich, AREA_SIZE Byte → readSaveB2W2
    bool valid = false;                 // alle gelesenen Blöcke haben eine gültige Prüfsumme
    bool fromBackup = false;            // mindestens ein Block aus der Sicherungskopie
    uint32_t count = 0;                 // Spar-Zähler der Kopie, deren Tabelle gilt
    std::vector<int> badBlocks;         // Blöcke, die in keiner Kopie stimmen (Nummern wie b2w2::Block::index)
};
// nullopt: zu klein oder in keiner Kopie eine gültige S2/W2-Fußzeile
std::optional<B2W2File> readSaveFileB2W2(const uint8_t* data, size_t size);

} // namespace nuzlocke
