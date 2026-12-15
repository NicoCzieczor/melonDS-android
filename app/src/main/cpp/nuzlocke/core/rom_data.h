// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Spieldaten aus der geladenen ROM (auch randomisiert): Kopie der Originaldaten, überschrieben mit den Werten aus der
// ROM. Gelesen werden Werte/Typen/Fangrate/Fähigkeiten/Ei-Gruppen/TM-Bits, Level-Attacken, Entwicklungen, Attacken
// (Typ, Klasse, Stärke, Genauigkeit, AP, Priorität) und wilde Pokémon je Begegnungstabelle (Zuordnung zu Orten aus den
// Originaldaten). Unverändert aus dem Original: Namen, Texte, Ei- und Tutor-Attacken.
//
// Platin (Dateien wie Hub Bosse/rando.js; die Original-ROM ergibt exakt die pret-Daten):
//   poketool/personal/pl_personal.narc · wotbl.narc · evo.narc · poketool/waza/pl_waza_tbl.narc ·
//   fielddata/encountdata/pl_enc_data.narc
// Schwarz 2 / Weiß 2 (Archive nach Nummer aus pokebw2; die deutsche Weiß-2-ROM ergibt exakt b2w2-original.json):
//   a/0/1/6 Personal · a/0/1/8 Level-Attacken · a/0/1/9 Entwicklungen · a/0/2/1 Attacken · a/1/2/7 wilde Pokémon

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
    int learnsetsChanged = 0;    // Level-Attacken oder TM/VM
    int evolutionsChanged = 0;
    int movesChanged = 0;
    int wildChanged = 0;         // Pokémon, deren Fundorte anders sind
};

// original: Originaldaten desselben Spiels (S2/W2: mit der Edition der ROM geladen, GameData::fromJson(…, "white2")).
// nullptr bei Fehler (Grund in *error) – auch, wenn Spiel oder Edition nicht zu original passen.
std::unique_ptr<GameData> gameDataFromRom(const GameData& original, const uint8_t* rom, size_t size,
                                          RomDataReport* report, std::string* error);

// Kurzer Fingerabdruck der Dateien, die gameDataFromRom liest – um zu merken, ob eine andere ROM geladen wurde,
// ohne alles neu zu lesen. 0 = kein Spiel, aus dem PokéHub Daten liest, oder kein lesbares ROM-Dateisystem.
uint64_t romDataFingerprint(const uint8_t* rom, size_t size);

// Kurzer Text, was anders ist als im Original („bei 490 Pokémon die Fundorte, bei 33 Pokémon die Entwicklungen“),
// leer = nichts
std::string romDataSummary(const RomDataReport& report);

} // namespace nuzlocke
