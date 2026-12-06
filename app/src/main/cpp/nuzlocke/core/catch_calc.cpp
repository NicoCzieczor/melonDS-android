// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/catch_calc.h"
#include "nuzlocke/core/game_data.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace nuzlocke {

namespace {

bool hasType(const std::vector<int>& types, const GameData& d, const char* key)
{
    for (int t : types)
        if (t >= 0 && t < int(d.types.size()) && d.types[t].key == key)
            return true;
    return false;
}

} // namespace

int estimateMaxHp(int baseHp, int level)
{
    // Gen 3+: (2·Basis + 15) · L / 100 + L + 10 (IV 15 im Schnitt, keine EVs) – wie Hub estimateHp
    return (2 * baseHp + 15) * level / 100 + level + 10;
}

double catchProbabilityGen4(int rate, int ballTenths, int maxHp, int curHp, CatchStatus status)
{
    // a = (Fangrate × Ball ÷ 10) × (3·maxKP − 2·KP) ÷ (3·maxKP); Schlaf/Eis ×2, sonst Status ×1,5
    int64_t a = (int64_t(rate) * ballTenths / 10) * (int64_t(maxHp) * 3 - int64_t(curHp) * 2) / (int64_t(maxHp) * 3);
    if (status == CatchStatus::SleepFreeze)
        a *= 2;
    else if (status == CatchStatus::Other)
        a = a * 15 / 10;
    if (a >= 255)
        return 1.0;
    if (a <= 0)
        return 0.0;
    // vier Schüttel-Prüfungen: b = 1048560 ÷ √√(16711680 ÷ a), je Prüfung Zufall 0…65535 < b
    const int64_t inner = int64_t(std::floor(std::sqrt(double(16711680 / a))));
    const int64_t root = int64_t(std::floor(std::sqrt(double(inner))));
    const int64_t b = 1048560 / root;
    return std::pow(double(std::min<int64_t>(b, 65536)) / 65536.0, 4);
}

int throwsNeeded(double p, double target)
{
    if (p >= 1) return 1;
    if (p <= 0) return -1;
    return int(std::ceil(std::log(1 - target) / std::log(1 - p)));
}

std::vector<BallChance> catchChances(const GameData& d, const CatchInput& in)
{
    std::vector<BallChance> out;
    if (in.species <= 0 || in.species > d.speciesCount())
        return out;
    const SpeciesInfo& s = d.species[in.species];
    const BattleData& b = in.form >= 0 && in.form < int(s.forms.size())
        ? static_cast<const BattleData&>(s.forms[in.form]) : static_cast<const BattleData&>(s);

    const int level = std::max(1, in.level);
    const int maxHp = estimateMaxHp(b.stats[0], level);
    int curHp = in.falseSwipe ? 1 : std::max(1, int(std::lround(maxHp * in.hpPercent / 100.0)));
    curHp = std::min(curHp, maxHp);
    const bool waterBug = hasType(b.types, d, "water") || hasType(b.types, d, "bug");

    struct Ball { int item; const char* key; double mult; const char* note; };
    const int passed = std::max(0, in.turn - 1);
    const Ball balls[] = {
        {4, "poke-ball", 1, ""},
        {3, "great-ball", 1.5, ""},
        {2, "ultra-ball", 2, ""},
        {1, "master-ball", 255, "fängt immer"},
        {5, "safari-ball", 1.5, "nur im Großmoor"},
        {6, "net-ball", waterBug ? 3.0 : 1.0, "×3 bei Wasser/Käfer"},
        {7, "dive-ball", in.diving ? 3.5 : 1, "×3,5 beim Surfen, Angeln, unter Wasser"},
        {8, "nest-ball", std::max(1.0, (40 - level) / 10.0), "stärker bei niedrigem Level"},
        {9, "repeat-ball", in.caughtBefore ? 3.0 : 1.0, "×3, wenn schon gefangen"},
        {10, "timer-ball", std::min(4.0, (passed + 10) / 10.0), "+0,1 je Runde, max. ×4"},
        {11, "luxury-ball", 1, ""},
        {12, "premier-ball", 1, ""},
        {13, "dusk-ball", in.darkOrCave ? 3.5 : 1, "×3,5 nachts und in Höhlen"},
        {14, "heal-ball", 1, ""},
        {15, "quick-ball", in.firstTurn ? 4.0 : 1.0, "×4 in der ersten Runde"},
    };

    for (const Ball& ball : balls)
    {
        BallChance c;
        c.item = ball.item;
        c.key = ball.key;
        c.name = ball.item < int(d.items.size()) ? d.items[ball.item].de : ball.key;
        c.multiplier = ball.mult;
        c.note = ball.note;
        if (ball.item == 1)
            c.probability = 1.0;   // Meisterball
        else
            c.probability = catchProbabilityGen4(b.catchRate, int(std::lround(ball.mult * 10)), maxHp, curHp, in.status);
        c.throwsFor90 = throwsNeeded(c.probability, 0.9);
        out.push_back(std::move(c));
    }
    return out;
}

} // namespace nuzlocke
