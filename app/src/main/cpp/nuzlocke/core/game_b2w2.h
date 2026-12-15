// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Spielmodul Schwarz 2 / Weiß 2 (Spielcode „IRE?“ / „IRD?“, S2/W2 Phase 5). Grundlage: RAM-Forschung an Nicos Dumps
// (CLAUDE.md 8.5 „RAM“, fixtures/w2-*.bin) und der Decomp fuddlesworth/pokebw2. Anders als Platin:
//
//  - Spielstand: Es gibt genau einen Live-Spielstand. Die Struktur SaveData (Heap) zeigt auf ihn (+0x34 data*), er
//    liegt im Datei-Layout am Stück (save_b2w2.h) – kein Raten zwischen Kopien. Liegengebliebene Reste (nach „Weiter“
//    ein alter Ladepuffer) werden nie genommen.
//  - Spielzeit und Ort stehen NICHT live im Spielstand: GameData hält eigene Kopien und schreibt sie erst beim Speichern
//    zurück. Der Locator bekommt deshalb die laufende Spielzeit (PlayTime aus GameData) und die Zone des Spielers
//    (GameData-Spieler +0) – und schneidet den Spielstand so heraus, wie ihn das Spiel beim Speichern ablegen würde:
//    Spielzeit in den Trainer-Block, Zone in den Spieler-Block (save_b2w2.h PLAY_TIME, PLAYER_ZONE). So liest
//    readSaveB2W2 RAM und .sav gleich. Auf dem Titelbild gibt es noch keine GameData → Spielzeit steht → kein Run
//    (gewollt, wie Platins Ladepuffer).
//  - Kampf: BattleSetup (Heap, nur während des Kampfs) mit Kampfart, Zone, Zeigern auf die Teams. Die Team-Kopien des
//    Kampfsystems führen die KP NICHT live – die stehen in den BattleMons (je Pokémon im Kampf, +0 Zeiger auf das
//    Pokémon in einer Kampf-Kopie → Schlüssel). Der Locator mischt deshalb keine Kampf-Kopien ein, sondern setzt KP,
//    KP max und Level aus den BattleMons ins Team (battleMonStats). Nach dem Kampf übernimmt der Spielstand das
//    Ergebnis (K.O. = 0 KP) wie bei Platin. Das BattleSetup ist nach dem Kampf sofort weg, sein Ergebnis-Feld steht
//    aber kurz vorher schon fest (Fang, Flucht …; Sieg = alle Gegner 0 KP) → findBattles meldet es im laufenden
//    Kampf, BattleWatch merkt es sich (Mitschnitt 15.12.2026, CLAUDE.md 8.5).
//
// Kein Qt, kein melonDS.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "nuzlocke/core/game_module.h"

namespace nuzlocke {

const GameModule& b2w2Module();

namespace b2w2 {

// Strukturen im RAM (Decomp pokebw2, an Nicos Dumps geprüft – CLAUDE.md 8.5 „RAM“). Offsets innerhalb der Struktur.
// SaveData (gfl/save/save_backup_system.c): u32 0, u32 0x26000, u32 0x26000, u32 Magic, …, +0x30 Größe, +0x34 data*
constexpr size_t SD_BACKUP = 0x04, SD_SIZE = 0x08, SD_MAGIC = 0x0C, SD_COUNT = 0x28, SD_DATA_SIZE = 0x30,
                 SD_DATA = 0x34, SD_END = 0x38;
// GameData (system/game/game_data.c, 0x318 Byte): +0 SaveControl* (dessen +0x10 = SaveData*), +0x114 eigener Spieler
// (PlayerState: u16 Zone …), +0x190 bag* (= data + 0x18400), +0x194 party* (= data + 0x18E00), +0x2F0 PlayTime*
// ({u16 Stunden, u8 Minuten, u8 Sekunden, u32 zuletzt gespeichert} – dieselben 4 Byte wie im Trainer-Block)
constexpr size_t GD_SAVE_CONTROL = 0x00, SC_SAVE_DATA = 0x10, GD_ZONE = 0x114, GD_BAG = 0x190, GD_PARTY = 0x194,
                 GD_PLAY_TIME = 0x2F0, GD_SIZE = 0x318;
constexpr size_t BAG_BLOCK = 0x18400;          // Beutel-Block im Spielstand (nur zum Erkennen der GameData)
// BattleSetup (system/battle/battle_setup.h): Kampfart, Stil, Feld (Zone +0x12), party*[4], trainers*[4], GameData*,
// Orden, Flags (BATTLE_SETUP_FLAG_*), Ergebnis, gefangener Platz
constexpr size_t BS_TYPE = 0x00, BS_STYLE = 0x04, BS_ZONE = 0x12, BS_MULTI_MODE = 0x22, BS_PARTIES = 0x24,
                 BS_TRAINERS = 0x48, BS_GAME_DATA = 0x70, BS_BADGES = 0x98, BS_FLAGS = 0x9C, BS_RESULT = 0xA8,
                 BS_CAPTURED_SLOT = 0xAC, BS_SIZE = 0xB0;
// BattleSetup.result (Decomp battle/battle_result.h BATTLE_RESULT_*) – andere Nummern als Platin (battle::Result)
constexpr uint32_t BATTLE_RESULT_DEFEAT = 0, BATTLE_RESULT_VICTORY = 1, BATTLE_RESULT_DRAW = 2, BATTLE_RESULT_FLEE = 3,
                   BATTLE_RESULT_FLEE_FOE = 4, BATTLE_RESULT_CAPTURE = 5, BATTLE_RESULT_NOT_SET = 7;
// Zone aller Verborgenen Lichtungen (pokebw2 generated/zones.txt ZONE_HIDDEN_GROTTO) – Kämpfe dort sind frei wie Statics
// (Nico 15.12.2026)
constexpr int ZONE_HIDDEN_GROTTO = 518;
// BattleFieldSituation.multiMode: 3 = mit Partner gegen zwei Trainer, 4 = allein gegen zwei Trainer, 5 = mit Partner
// gegen zwei Wilde (die Gegner stehen dann in party[1] und party[3], der Partner in party[2])
constexpr uint8_t MULTI_TRAINER_2V2 = 3, MULTI_TRAINER_1V2 = 4, MULTI_WILD_MULTI = 5;
constexpr uint32_t BTL_TYPE_WILD = 0, BTL_TYPE_TRAINER = 1, BTL_TYPE_FACILITY = 2, BTL_TYPE_COMM = 3,
                   BTL_TYPE_CAPTURE_DEMO = 4;
constexpr uint32_t BTL_STYLE_SINGLE = 0, BTL_STYLE_ROTATION = 3;
// BattleSetup.flags (BATTLE_SETUP_FLAG_*, system/battle/battle_setup.h)
constexpr uint32_t SETUP_FLAG_FISHING = 1u << 0, SETUP_FLAG_LEGENDARY = 1u << 2, SETUP_FLAG_ROAMING = 1u << 3,
                   SETUP_FLAG_DREAM = 1u << 4, SETUP_FLAG_DARK_GRASS = 1u << 5, SETUP_FLAG_BOXES_FULL = 1u << 6,
                   SETUP_FLAG_AMBUSH = 1u << 7, SETUP_FLAG_NO_BLACKOUT = 1u << 8, SETUP_FLAG_N_POKEMON = 1u << 13,
                   SETUP_FLAG_EFFECT_ENCOUNTER = 1u << 14, SETUP_FLAG_DISGUISED = 1u << 15,
                   SETUP_FLAG_NO_BALLS = 1u << 16;
// BattleMon (battle/battle_pokemon_param.h, 0x1F8 Byte): +0 PartyPkm* (Pokémon in einer Kampf-Kopie), +0xC Art,
// +0xE KP max, +0x10 KP, +0x18 Level
constexpr size_t BM_SRC = 0x00, BM_SPECIES = 0x0C, BM_MAX_HP = 0x0E, BM_HP = 0x10, BM_LEVEL = 0x18, BM_SIZE = 0x1F8;

// Wo der Live-Spielstand liegt (Offsets im RAM, ram[0] = DS-Adresse 0x02000000)
struct SaveDataRef
{
    size_t saveData = 0;     // SaveData-Struktur
    size_t area = 0;         // Spielstand (SaveData→data), Anfang = Box-Block wie in der .sav
};
std::optional<SaveDataRef> findSaveData(const uint8_t* ram, size_t size);
// GameData (gibt es erst nach „Weiter“ bzw. „Neues Spiel“); erkannt an bag*/party* in den Spielstand und SaveControl
std::optional<size_t> findGameData(const uint8_t* ram, size_t size, const SaveDataRef& save);
// Laufende Spielzeit (aus GameData)
std::optional<PlayTime> gameDataPlayTime(const uint8_t* ram, size_t size, size_t gameData);
// Zone, in der der Spieler steht (GameData::maps), -1 = unbekannt
int gameDataZone(const uint8_t* ram, size_t size, size_t gameData);
// BattleSetup des laufenden Kampfs (zeigt auf die GameData, Team 0 ist eine gefundene Team-Struktur)
std::optional<size_t> findBattleSetup(const uint8_t* ram, size_t size, size_t gameData,
                                      const std::vector<PartyCopy>& parties);

// Alle Team-Strukturen (Kapazität 6, Anzahl 1–6, 6 × 220 Byte) mit einem gültigen Pokémon unter den ersten beiden
std::vector<PartyCopy> findParties(const uint8_t* ram, size_t size);
// Live-Werte der Pokémon im laufenden Kampf (BattleMons) je Schlüssel – nur, solange es ein BattleSetup gibt
std::vector<BattleMonStats> findBattleMons(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties);

} // namespace b2w2
} // namespace nuzlocke
