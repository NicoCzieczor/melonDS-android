// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/games.h"

namespace nuzlocke {

GameId identifyGame(const std::string& gameCode)
{
    // Die Pokémon-Hauptspiele auf dem DS (erste drei Zeichen des Spielcodes)
    struct Entry { const char* code; const char* key; const char* name; int gen; const char* data; };
    static const Entry GAMES[] = {
        {"ADA", "diamond", "Diamant", 4, ""},
        {"APA", "pearl", "Perl", 4, ""},
        {"CPU", "platinum", "Platin", 4, "pt-original.json"},
        {"IPK", "heartgold", "HeartGold", 4, ""},
        {"IPG", "soulsilver", "SoulSilver", 4, ""},
        {"IRB", "black", "Schwarz", 5, ""},
        {"IRA", "white", "Weiß", 5, ""},
        {"IRE", "black2", "Schwarz 2", 5, "b2w2-original.json"},
        {"IRD", "white2", "Weiß 2", 5, "b2w2-original.json"},
    };
    if (gameCode.size() >= 3)
        for (const Entry& e : GAMES)
            if (gameCode.compare(0, 3, e.code) == 0)
                return {e.key, e.name, e.gen, e.data};
    return {};
}

} // namespace nuzlocke
