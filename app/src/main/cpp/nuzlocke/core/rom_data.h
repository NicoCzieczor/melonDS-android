// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Spieldaten aus der geladenen ROM (Platin, auch randomisiert): Kopie der Originaldaten, überschrieben mit den Werten
// aus der ROM. Dateien und Formate wie Hub Bosse/rando.js; geprüft: Die Original-ROM ergibt exakt die pret-Daten.
//   poketool/personal/pl_personal.narc   Werte, Typen, Fangrate, Fähigkeiten, Ei-Gruppen, TM/VM-Bits (44 Byte je Art)
//   poketool/personal/wotbl.narc         Level-Attacken
//   poketool/personal/evo.narc           Entwicklungen
//   poketool/waza/pl_waza_tbl.narc       Attacken (Typ, Klasse, Stärke, Genauigkeit, AP, Priorität)
//   fielddata/encountdata/pl_enc_data.narc   wilde Pokémon je Begegnungstabelle (Zuordnung zu Orten aus den Originaldaten)
// Unverändert aus dem Original: Namen, Texte, Ei- und Tutor-Attacken, Größe/Gewicht.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace nuzlocke {

class GameData;

struct RomDataReport
{
    std::string gameCode;
    int speciesChanged = 0;      // Werte/Typen/Fähigkeiten/Fangrate anders als im Original
    int learnsetsChanged = 0;
    int evolutionsChanged = 0;
    int movesChanged = 0;
    int wildChanged = 0;         // Pokémon, deren Fundorte anders sind
};

std::unique_ptr<GameData> gameDataFromRom(const GameData& original, const uint8_t* rom, size_t size,
                                          RomDataReport* report, std::string* error);

// Kurzer Fingerabdruck der Dateien, die gameDataFromRom liest – um zu merken, ob eine andere ROM geladen wurde,
// ohne alles neu zu lesen. 0 = kein lesbares ROM-Dateisystem.
uint64_t romDataFingerprint(const uint8_t* rom, size_t size);

} // namespace nuzlocke
