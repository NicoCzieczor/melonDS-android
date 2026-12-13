// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Spielmodul Platin (Spielcode „CPU?“) und die Platin-eigenen Suchen dahinter.
//
// Spielstand: liegt im RAM 1:1 wie in der .sav – General-Block und direkt dahinter der Storage-Block (CLAUDE.md 8.3,
// Layout save_block.h). Gefunden wird er über seine Team-Struktur: an jeder 4-Byte-Stelle „Kapazität 6, Anzahl 1–6“,
// dahinter gültige Team-Pokémon (PK4, auch Zwischenstände), davor ein Trainer, dem eines davon gehört, und eine
// plausible Spielzeit. Kämpfe über die FieldBattleDTO (CLAUDE.md 8.3 „Kampf-Struktur“, battle.h).
//
// Die Funktionen hier sind dieselben wie bis 13.12.2026 in locator.cpp/battle.cpp – nur umgezogen (Tests rufen sie
// direkt auf).

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "nuzlocke/core/game_module.h"

namespace nuzlocke {

const GameModule& platinumModule();

namespace pt {

// Aufbau der FieldBattleDTO (Offsets; pret field_battle_data_transfer.h)
constexpr size_t DTO_TYPE = 0x00, DTO_PARTIES = 0x04, DTO_RESULT = 0x14, DTO_TRAINERS = 0x18, DTO_LABEL = 0x158,
                 DTO_MAP = 0x15C, DTO_STATUS = 0x190, DTO_SIZE = 0x194;

// Alle Team-Strukturen im RAM mit mindestens einem gültigen Pokémon unter den ersten beiden Plätzen
std::vector<PartyCopy> findParties(const uint8_t* ram, size_t size);
// Alle Kopien des Spielstands im RAM (siehe oben)
std::vector<SaveCandidate> findSaveBlocks(const uint8_t* ram, size_t size);
// Dasselbe aus schon gefundenen Team-Strukturen (spart die zweite Suche)
std::vector<SaveCandidate> saveBlocksFrom(const std::vector<PartyCopy>& parties, const uint8_t* ram, size_t size);
// Warum ist die Kopie an offset gerade kein gültiger Spielstand? (Diagnose, Text für das Log)
std::string explainSaveBlock(const uint8_t* ram, size_t size, size_t offset);
// Fingerabdrücke der Bereiche: Trainer (ohne Spielzeit), Team-Kopf, 6 Team-Plätze, Pension, 18 Boxen, Rest des
// Storage-Blocks, beobachtete Bytes
SaveRegions saveRegions(const uint8_t* general, const uint8_t* storage, const std::vector<size_t>& watch = {});
// Alle Kampf-Strukturen im RAM (laufende und Reste). active = Kampf läuft.
std::vector<BattleCandidate> findBattles(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties);

} // namespace pt
} // namespace nuzlocke
