// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Spielmodul Omega Rubin / Alpha Saphir (3DS, Gen 6; ORAS Phase 3). Erkannt an der Title-ID statt am DS-Spielcode:
// Der 3DS-Teil (Azahar-Fork, src/pokehub3ds) gibt sie als 16 Hex-Ziffern weiter („000400000011C400“).
//
// Phase 3 kann nur den Spielstand lesen (readSave, save_oras.h) und ein Team-Pokémon wieder einsetzen. Alles mit RAM
// (Team-Strukturen, Live-Spielstand, Kämpfe) kommt mit der RAM-Forschung in Phase 4 – bis dahin liefert das Modul dort
// nichts, und der Locator findet für ORAS keinen Stand.
//
// Kein Qt, kein Emulator.

#pragma once

#include <string>

#include "nuzlocke/core/game_module.h"

namespace nuzlocke {

const GameModule& orasModule();

namespace oras {
// Title-IDs (Omega Rubin, Alpha Saphir) – gelten weltweit für alle Sprachen
constexpr const char* TITLE_OR = "000400000011C400";
constexpr const char* TITLE_AS = "000400000011C500";
// Title-ID als Spielcode wie im 3DS-Teil: 16 Hex-Ziffern, Großbuchstaben
std::string titleCode(unsigned long long titleId);
} // namespace oras

} // namespace nuzlocke
