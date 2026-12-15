// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Welches Pokémon-Spiel ist geladen? Erkennung am 4-stelligen Spielcode im ROM-Header (z. B. „CPUD“ = Platin, deutsch;
// die ersten drei Zeichen = Spiel, das vierte = Sprache/Region). 3DS-Spiele an der Title-ID als 16 Hex-Ziffern
// („000400000011C400“ = Omega Rubin). Daten (Pokédex, Fundorte …) gibt es je Spiel.

#pragma once

#include <string>

namespace nuzlocke {

struct GameId
{
    std::string key;       // "platinum", "white2" … (leer = kein bekanntes Pokémon-Spiel)
    std::string nameDe;    // „Platin“, „Weiß 2“ …
    int generation = 0;
    // Originaldaten für die Nachschlage-Seiten („pt-original.json“, „b2w2-original.json“ für beide Editionen; mit
    // GameData::fromJson(…, key) laden), leer = (noch) keine
    std::string dataFile;
};

GameId identifyGame(const std::string& gameCode);

} // namespace nuzlocke
