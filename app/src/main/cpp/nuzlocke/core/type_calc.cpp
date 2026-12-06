// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/type_calc.h"
#include "nuzlocke/core/game_data.h"

#include <algorithm>

namespace nuzlocke {

namespace {

bool validType(const GameData& data, int t)
{
    return t >= 0 && t < int(data.types.size());
}

void sortInto(TypeGroups& g, int type, double mult)
{
    if (mult >= 4) g.x4.push_back(type);
    else if (mult >= 2) g.x2.push_back(type);
    else if (mult >= 1) g.x1.push_back(type);
    else if (mult >= 0.5) g.x05.push_back(type);
    else if (mult > 0) g.x025.push_back(type);
    else g.x0.push_back(type);
}

} // namespace

int realTypeCount(const GameData& data)
{
    int n = int(data.types.size());
    if (n > 0 && data.types[n - 1].key == "mystery")
        n--;
    return n;
}

double typeEffectiveness(const GameData& data, int atk, int def1, int def2)
{
    if (!validType(data, atk) || !validType(data, def1))
        return 1.0;
    double mult = data.typeChart[atk][def1];
    if (validType(data, def2) && def2 != def1)
        mult *= data.typeChart[atk][def2];
    return mult;
}

TypeGroups defenseProfile(const GameData& data, int def1, int def2)
{
    TypeGroups g;
    for (int atk = 0; atk < realTypeCount(data); atk++)
        sortInto(g, atk, typeEffectiveness(data, atk, def1, def2));
    return g;
}

TypeGroups offenseProfile(const GameData& data, int atk)
{
    TypeGroups g;
    for (int def = 0; def < realTypeCount(data); def++)
        sortInto(g, def, typeEffectiveness(data, atk, def));
    return g;
}

std::vector<int> speciesWithTypes(const GameData& data, int t1, int t2)
{
    if (t2 == t1)
        t2 = -1;
    std::vector<int> out;
    for (size_t i = 1; i < data.species.size(); i++)
    {
        const std::vector<int>& types = data.species[i].types;
        const bool match = (t2 < 0)
            ? (types.size() == 1 && types[0] == t1)
            : (types.size() == 2 && std::find(types.begin(), types.end(), t1) != types.end()
                                 && std::find(types.begin(), types.end(), t2) != types.end());
        if (match)
            out.push_back(int(i));
    }
    return out;
}

} // namespace nuzlocke
