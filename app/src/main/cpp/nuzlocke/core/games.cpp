// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/games.h"

#include <cctype>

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
    // 3DS: Title-ID als 16 Hex-Ziffern (Azahar-Fork, src/pokehub3ds) – gilt weltweit für alle Sprachen
    static const Entry GAMES_3DS[] = {
        {"0004000000055D00", "x", "X", 6, ""},
        {"0004000000055E00", "y", "Y", 6, ""},
        {"000400000011C400", "omegaruby", "Omega Rubin", 6, "oras-original.json"},
        {"000400000011C500", "alphasapphire", "Alpha Saphir", 6, "oras-original.json"},
    };
    if (gameCode.size() == 16)
    {
        std::string upper = gameCode;
        for (char& c : upper)
            c = char(std::toupper(static_cast<unsigned char>(c)));
        for (const Entry& e : GAMES_3DS)
            if (upper == e.code)
                return {e.key, e.name, e.gen, e.data};
        return {};
    }
    if (gameCode.size() >= 3)
        for (const Entry& e : GAMES)
            if (gameCode.compare(0, 3, e.code) == 0)
                return {e.key, e.name, e.gen, e.data};
    return {};
}

} // namespace nuzlocke
