// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Welches Pokémon-Spiel ist geladen? Erkennung am 4-stelligen Spielcode im ROM-Header (z. B. „CPUD“ = Platin, deutsch;
// die ersten drei Zeichen = Spiel, das vierte = Sprache/Region). Daten (Pokédex, Fundorte …) gibt es je Spiel.

#pragma once

#include <string>

namespace nuzlocke {

struct GameId
{
    std::string key;       // "platinum", "heartgold" … (leer = kein bekanntes Pokémon-Spiel)
    std::string nameDe;    // „Platin“, „HeartGold“ …
    int generation = 0;
};

GameId identifyGame(const std::string& gameCode);

} // namespace nuzlocke
