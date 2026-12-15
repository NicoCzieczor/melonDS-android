// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Spielmodul Omega Rubin / Alpha Saphir (3DS, Gen 6). Erkannt an der Title-ID statt am DS-Spielcode: Der 3DS-Teil
// (Azahar-Fork, src/pokehub3ds) gibt sie als 16 Hex-Ziffern weiter („000400000011C400“).
//
// RAM (ORAS Phase 4, an Nicos Dumps erforscht – CLAUDE.md 8.6): Das Modul bekommt den Heap des Spiels als einen Block
// (ram[0] = 0x08000000, ram3ds::heapImage). Anders als bei den DS-Spielen:
//
//  - Spielstand: liegt nicht am Stück, sondern in 58 Block-Objekten (je C++-Objekt mit vtable, Daten ab +4 oder +8)
//    hintereinander in einem SaveData-Objekt. Daneben stehen dieselben letzten 0x200 Byte wie in der Datei „main“
//    (Verzeichnis „BEEF“) und eine Zeigertabelle auf die 58 Objekte. cutSave setzt daraus die Datei zusammen →
//    readSaveORAS liest RAM und Datei gleich. Schon auf dem Titelbild geladen.
//  - Team, Spielzeit und Ort stehen NICHT live in ihren Blöcken (nur beim Speichern geschrieben). Live sind sie in
//    GameData: PokeParty (6 × PokemonParam*: Box-Teil + Kampfwerte, je verschlüsselt wie PK6), PlayTime-Objekt, Zone.
//    cutSave schreibt sie dort ein, wo das Spiel sie beim Speichern ablegt (wie S2/W2).
//  - Kampf: BattleSetup (Heap) mit Zeigern auf das eigene und das gegnerische Team; KP im Kampf in den BattleMons
//    (Aufbau wie S2/W2). Nach dem Kampf stehen die KP wieder live im Team.
//
// Kein Qt, kein Emulator.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "nuzlocke/core/game_module.h"

namespace nuzlocke {

const GameModule& orasModule();

namespace oras {
// Title-IDs (Omega Rubin, Alpha Saphir) – gelten weltweit für alle Sprachen
constexpr const char* TITLE_OR = "000400000011C400";
constexpr const char* TITLE_AS = "000400000011C500";
// Title-ID als Spielcode wie im 3DS-Teil: 16 Hex-Ziffern, Großbuchstaben
std::string titleCode(unsigned long long titleId);

// --- Strukturen im Heap (CLAUDE.md 8.6; Offsets innerhalb des Objekts) ---
constexpr uint32_t RAM_BASE = 0x08000000;           // ram[0]
// SaveData: vtable, +4 Footer-Objekt*, ab +8 die 58 Block-Objekte. Footer-Objekt: vtable, 0, dann die letzten 0x200
// Byte der Datei → „BEEF“ bei Footer-Objekt + 0x18. Zeigertabelle der Block-Objekte bei BEEF − 0x130.
constexpr size_t SD_FOOTER = 0x04, SD_FIRST_BLOCK = 0x08;
constexpr size_t FOOTER_BEEF = 0x18, BEEF_TO_TABLE = 0x130;
// GameData: +0 SaveData*, +0x14 PokeParty*, +0x18 PlayTime-Objekt* (vtable, dann u16 Stunden, u8 Minuten, u8 Sekunden),
// +0x42 u16 Zone des Spielers
constexpr size_t GD_SAVE_DATA = 0x00, GD_PARTY = 0x14, GD_PLAY_TIME = 0x18, GD_ZONE = 0x42, PT_TIME = 0x04;
// PokeParty: 6 × PokemonParam*, u8 Anzahl. PokemonParam: vtable, +4 → Box-Teil (232 Byte), +8 → Kampfwerte (28 Byte
// = PK6 0xE8–0x103), beide verschlüsselt mit der EC
constexpr size_t PP_MONS = 0x00, PP_COUNT = 0x18, PM_CORE = 0x04, PM_CALC = 0x08, PK6_CALC_SIZE = 28;
// BattleSetup (Phase 4 Teil 3, an 9 Kampf-Dumps): +0x10 Zustand (1 Kampf läuft, 2 vorbei), +0x30 1 = Trainerkampf,
// +0x4A u16 Ort des Kampfs (Nummer wie der Fangort), +0x7C eigenes PokeParty*, +0x80 Gegner-PokeParty*, +0x8C
// MyStatus-Objekt* (Block 17), +0xA0 Trainer-Daten* (nur im Trainerkampf; dort +8 = 720 bei Nicos einzigem Trainer –
// vermutlich die ID, ungeprüft, daher nicht benutzt), +0xAC GameData*, +0xB0 MyItem-
// Objekt* (Block 1), +0x14C Ergebnis (u8, wie S2/W2: 0 Niederlage, 1 Sieg – steht im Kampf schon auf 1 –, 2 Remis,
// 3 Flucht, 4 Gegner flieht, 5 Fang). Nach dem Kampf: Team-Zeiger 0, Zustand 2, der Rest bleibt mit Ergebnis liegen
// (bis zum nächsten Kampf).
constexpr size_t BS_STATE = 0x10, BS_TRAINER = 0x30, BS_LOCATION = 0x4A, BS_PARTY_OWN = 0x7C, BS_PARTY_FOE = 0x80,
                 BS_MY_STATUS = 0x8C, BS_TRAINER_DATA = 0xA0, BS_GAME_DATA = 0xAC, BS_MY_ITEM = 0xB0,
                 BS_RESULT = 0x14C;
constexpr uint32_t BS_STATE_RUNNING = 1, BS_STATE_DONE = 2;
constexpr uint8_t BATTLE_RESULT_DEFEAT = 0, BATTLE_RESULT_VICTORY = 1, BATTLE_RESULT_DRAW = 2, BATTLE_RESULT_FLEE = 3,
                  BATTLE_RESULT_FLEE_FOE = 4, BATTLE_RESULT_CAPTURE = 5;
// BattleMon (wie S2/W2): +0 PokemonParam* (Kampf-Kopie), +0xC Art, +0xE KP max, +0x10 KP, +0x18 Level
constexpr size_t BM_SRC = 0x00, BM_SPECIES = 0x0C, BM_MAX_HP = 0x0E, BM_HP = 0x10, BM_LEVEL = 0x18;

// Wo der Spielstand liegt (Offsets in ram)
struct SaveRef
{
    size_t saveData = 0;                   // SaveData-Objekt
    size_t beef = 0;                       // „BEEF“ im Footer (Datei-Stelle BLOCK_MAGIC)
    std::array<size_t, 58> blocks{};       // Daten je Block (Objekt + 4 bzw. + 8)
    std::array<uint32_t, 58> lengths{};    // Länge je Block (aus dem Verzeichnis)
    std::array<size_t, 58> fileOffsets{};  // Stelle in der Datei „main“
    uint32_t myStatusObject = 0;           // Adresse des Block-17-Objekts (MyStatus) – Erkennung des BattleSetup
};
std::optional<SaveRef> findSave(const uint8_t* ram, size_t size);
// SaveRef zu einem bekannten SaveData-Objekt (ohne Suche)
std::optional<SaveRef> saveAt(const uint8_t* ram, size_t size, size_t saveData);
// GameData zeigt auf SaveData, hat ein gültiges PokeParty und eine glaubhafte Spielzeit
std::optional<size_t> findGameData(const uint8_t* ram, size_t size, const SaveRef& save);
std::optional<PlayTime> gameDataPlayTime(const uint8_t* ram, size_t size, size_t gameData);
int gameDataZone(const uint8_t* ram, size_t size, size_t gameData);
std::optional<size_t> gameDataParty(const uint8_t* ram, size_t size, size_t gameData);
// PokeParty lesen (Pokémon entschlüsselt im 260-Byte-Format); nullopt = keine glaubhafte PokeParty
std::optional<PartyCopy> readPokeParty(const uint8_t* ram, size_t size, size_t offset);

struct BattleSetupRef
{
    size_t offset = 0;
    bool running = false;                  // Team-Zeiger gesetzt (Kampf läuft); false = Rest nach dem Kampf
};
// Alle BattleSetups (laufend und Reste nach dem Kampf) – erkannt an MyStatus-, GameData- und MyItem-Zeiger
std::vector<BattleSetupRef> findBattleSetups(const uint8_t* ram, size_t size, const SaveRef& save);
// Das BattleSetup des laufenden Kampfs (eigenes und Gegner-Team gültig), sonst nullopt
std::optional<BattleSetupRef> findBattleSetup(const uint8_t* ram, size_t size, const SaveRef& save);
// Ergebnis-Feld (BS_RESULT) → PokéHub-Wert battle::Result
int battleResult(uint8_t raw);
// Live-Werte der Pokémon im Kampf (BattleMons) je Schlüssel – nur sinnvoll, solange ein Kampf läuft
std::vector<BattleMonStats> findBattleMons(const uint8_t* ram, size_t size);
} // namespace oras

} // namespace nuzlocke
