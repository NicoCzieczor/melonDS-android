// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Platin-Spielstand: General-Block (Trainer, Team, Pension …) und Storage-Block (PC-Boxen) lesen.
// Gilt für die .sav genauso wie für den RAM – dort liegen beide Blöcke 1:1 hintereinander (CLAUDE.md 8.3, geprüft).
// Port von Hub SaveViewer/pt-save.js (LAYOUTS.pt, parse, pickBlock, crc16), dort nach PKHeX. Aufbau: CLAUDE.md 8.2.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "nuzlocke/core/pk4.h"

namespace nuzlocke {

class GameData;

namespace pt {
// Datei
constexpr size_t SAVE_RAW_SIZE = 0x80000;     // 512 KB
constexpr size_t PARTITION = 0x40000;         // zwei Hälften, das Spiel schreibt abwechselnd
constexpr size_t FOOTER_SIZE = 0x14;          // am Blockende: Spar-Zähler (2 × u32), Größe, Magic, CRC16
constexpr uint32_t MAGIC_INTL = 0x20060623, MAGIC_KOR = 0x20070903;
// Blöcke (Größe jeweils mit Footer); Storage steht direkt hinter General
constexpr size_t GENERAL_SIZE = 0xCF2C;
constexpr size_t STORAGE_OFFSET = 0xCF2C;
constexpr size_t STORAGE_SIZE = 0x121E4;
// im General-Block
constexpr size_t TRAINER = 0x68;
constexpr size_t PARTY_CAPACITY = 0x98;       // u32, immer 6
constexpr size_t PARTY_COUNT = 0x9C;          // u32
constexpr size_t PARTY = 0xA0;                // 6 × 236 Byte
constexpr size_t DAYCARE = 0x1654;            // 2 × 236 Byte (davon 136 Pokémon, letzte 4 Byte = gesammelte EP)
constexpr size_t RIVAL = 0x27E8, RIVAL_BYTES = 14;
// Skript-Variablen und -Flags (CLAUDE.md 8.4, Nummern aus pret generated/vars_flags.txt; wie PKHeX SAV4Pt)
constexpr size_t VARS = 0xDAC;                // u16 je Variable, Index = Nummer − VAR_FIRST
constexpr int VAR_FIRST = 0x4000, VAR_COUNT = 288;
constexpr size_t FLAGS = 0xFEC;               // Flag n = Byte FLAGS + n/8, Bit n%8 (direkt hinter den Variablen)
constexpr int FLAG_COUNT = 0xB60;             // gespeicherte Flags; darüber nur zur Laufzeit
constexpr int TRAINER_FLAGS = 0x550;          // Flag „Trainer besiegt“ = TRAINER_FLAGS + Trainer-ID (nicht bei Story-Kämpfen)
// Aktueller Ort des Spielers (pret FieldOverworldState.player, struct Location: i32 Karte, Warp, x, z, Blickrichtung).
// Das Spiel schreibt hier live hinein (auch beim Übergang Route → Stadt ohne Tür), Nummer = pret map_headers.txt.
// Gefunden 10.12.2026 (pret field_overworld_state.h + save_table.c), geprüft an 8 Dumps (Route 201/219, Sandgemme).
constexpr size_t PLAYER_LOCATION = 0x1280;
constexpr int MAP_COUNT_MAX = 0x1000;         // Nummern darüber (MAP_HEADER_DYNAMIC 4095 …) = unbekannt
// im Trainer-Bereich (relativ zu TRAINER)
constexpr size_t PLAY_TIME = 0x22;            // u16 Stunden, u8 Minuten, u8 Sekunden
// im Storage-Block
constexpr size_t CURRENT_BOX = 0;
constexpr size_t BOXES = 4;                   // 18 × 30 Plätze à 136 Byte, lückenlos
constexpr size_t BOX_NAMES = 0x11EE4;         // 18 × 40 Byte
constexpr size_t WALLPAPERS = 0x121B4;
constexpr int BOX_COUNT = 18, BOX_SLOTS = 30;
} // namespace pt

struct PlayTime
{
    int hours = 0, minutes = 0, seconds = 0;
    long long totalSeconds() const { return hours * 3600LL + minutes * 60LL + seconds; }
};

struct TrainerInfo
{
    std::string name;
    int tid = 0, sid = 0;
    uint32_t money = 0;
    int gender = 0, language = 0;
    std::array<bool, 8> badges{};
    int badgeCount = 0;
    bool gameClear = false, nationalDex = false;
    int coins = 0;
    PlayTime playTime;
    std::string rival;
};

struct BoxInfo
{
    std::string name;
    int wallpaper = 0;
    std::array<std::optional<Pokemon>, pt::BOX_SLOTS> mons;   // nicht „slots“ – das ist in Qt ein Makro
};

struct DaycareMon
{
    Pokemon mon;
    uint32_t gainedExp = 0;   // in der Pension gesammelt
    int levelNow = 0;         // Level mit den gesammelten EP
};

// Platz mit falscher Prüfsumme (kaputt oder mitten im Schreiben gelesen)
struct BadSlot
{
    enum Area { Party, Box, Daycare } area = Party;
    int box = -1, slot = 0;
};

struct SaveContents
{
    std::string game;                     // Spiel (GameModule::key), z. B. "platinum"; leer = unbekannt
    TrainerInfo trainer;
    std::vector<Pokemon> party;
    std::vector<BoxInfo> boxes;           // leer, wenn ohne Storage-Block gelesen
    std::vector<DaycareMon> daycare;
    int currentBox = 0;
    std::vector<BadSlot> badSlots;
    std::vector<bool> fightsDone;         // je GameData::fights: gewonnen (Marker erfüllt, Champ-Titel → alle)
    int map = -1;                         // aktuelle Karte des Spielers (GameData::maps), -1 = unbekannt
};

// Ort des Spielers im Spielstand (im RAM live)
struct PlayerLocation
{
    int map = -1;                         // GameData::maps, -1 = unbekannt
    int x = 0, z = 0;                     // Feld-Koordinaten
};

// general/storage zeigen auf den Blockanfang (in der Datei oder im RAM); der Aufrufer sorgt dafür, dass
// GENERAL_SIZE bzw. STORAGE_SIZE Byte lesbar sind. storage = nullptr → ohne Boxen.
// Live-Stand aus dem RAM: lieber readLive (game_module.h) – das nimmt das Modul des Spiels.
SaveContents readSaveBlocks(const GameData& data, const uint8_t* general, const uint8_t* storage);
TrainerInfo readTrainer(const GameData& data, const uint8_t* general);
PlayTime readPlayTime(const uint8_t* general);
PlayerLocation readPlayerLocation(const uint8_t* general);

// Skript-Variable (Nummer 0x4000 …) bzw. Flag aus dem General-Block; außerhalb des gespeicherten Bereichs 0 / false
int readVar(const uint8_t* general, int nr);
bool readFlag(const uint8_t* general, int nr);
// Normaler Trainer besiegt (Story-Kämpfe setzen dieses Flag nicht – dafür readFightsDone)
bool trainerDefeated(const uint8_t* general, int trainerId);
// Story-Kämpfe (GameData::fights): je Kampf, ob sein Marker erfüllt ist; mit Champ-Titel alle
std::vector<bool> readFightsDone(const GameData& data, const uint8_t* general, const TrainerInfo& trainer, int partyCount);
// Dasselbe für jedes Spiel: var/flag lesen dessen Skript-Variablen. Kämpfe ohne Marker gelten als geschafft, sobald
// ein späterer Kampf über seinen Orden geschafft ist (wie fightsDoneByBadges); mit trainer.gameClear alle.
std::vector<bool> fightsDoneFrom(const GameData& data, const TrainerInfo& trainer, int partyCount,
                                 const std::function<int(int)>& var, const std::function<bool(int)>& flag);
// Bytes im General-Block, in denen die Story-Marker (Variablen/Flags) stehen – für Locator::watchGeneralBytes
std::vector<size_t> storyMarkerBytes(const GameData& data);
// Alles, was der Locator zusätzlich beobachten soll: Story-Marker + Nummer der aktuellen Karte (nicht x/z – ändern
// sich bei jedem Schritt)
std::vector<size_t> watchedGeneralBytes(const GameData& data);

// CRC16 der Gen-4-Spielstände (über einen Block ohne Footer)
uint16_t crc16Gen4(const uint8_t* b, size_t len);

// .sav-Datei: aktuellen General- und Storage-Block finden (wie pickBlock in pt-save.js): höherer Spar-Zähler gewinnt;
// ist dieser Block kaputt (CRC), der ältere. Versteht rohe .sav (512 KB oder größer), DeSmuME .dsv und Action Replay.
struct SaveFileBlocks
{
    size_t general = 0, storage = 0;      // Position in data
    bool generalValid = false, storageValid = false;
    bool fallback = false;                // älterer Block genommen
};
// nullopt: zu klein oder kein Platin-Spielstand
std::optional<SaveFileBlocks> findSaveFileBlocks(const uint8_t* data, size_t size);

} // namespace nuzlocke
