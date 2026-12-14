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

std::string itemName(const GameData& d, int item, const char* fallback)
{
    return item < int(d.items.size()) && !d.items[item].de.empty() ? d.items[item].de : fallback;
}

// ── Festkomma der DS-Hardware (NitroSDK fx.h / fx_cp.c, wie in pokebw2 lib/nitro) ──
// fx32 = Zahl × 4096. Gerechnet wird in 64 Bit: Bei echten Spielwerten läuft im Spiel nichts über (die 32-Bit-Grenze
// bräuchte bei Fangrate 255 über 685 Max-KP), das Ergebnis ist also dasselbe.
constexpr int64_t FX_ONE = 4096;

int64_t fxMul(int64_t a, int64_t b) { return (a * b + 0x800) >> 12; }

// Divider im Modus 64/32: (Zähler << 32) ÷ Nenner, abgeschnitten; dann auf 12 Nachkommabits gerundet
int64_t fxDiv(int64_t numer, int64_t denom)
{
    if (denom == 0) return 0;
    const int64_t q = (numer * (int64_t(1) << 32)) / denom;
    return (q + 0x80000) >> 20;
}

uint64_t isqrt64(uint64_t v)
{
    uint64_t r = uint64_t(std::sqrt(double(v)));
    while (r > 0 && r * r > v) r--;
    while ((r + 1) * (r + 1) <= v) r++;
    return r;
}

// Wurzel-Einheit: √(x << 32) als ganze Zahl, dann (+ 0x200) >> 10
int64_t fxSqrt(int64_t x)
{
    if (x <= 0) return 0;
    const uint64_t r = isqrt64(uint64_t(uint32_t(x)) << 32);
    return int64_t((r + 0x200) >> 10);
}

// FX32_CONST(x) = (fx32)(x · 4096 + 0,5)
constexpr int64_t fxConst(double x) { return int64_t(x * 4096 + 0.5); }

// Dunkles Gras: je weniger gefangene Arten, desto schwerer (GetDarkGrassCaptureMod)
int64_t darkGrassMod(int caught)
{
    if (caught > 600) return FX_ONE;
    if (caught > 450) return fxConst(0.9);
    if (caught > 300) return fxConst(0.8);
    if (caught > 150) return fxConst(0.7);
    if (caught > 30) return fxConst(0.5);
    return fxConst(0.3);
}

// Kritischer Fang: Faktor je gefangene Arten, bis 30 Arten gibt es keinen (CheckCriticalCapture)
int64_t criticalRatio(int caught)
{
    if (caught > 600) return fxConst(2.5);
    if (caught > 450) return fxConst(2);
    if (caught > 300) return fxConst(1.5);
    if (caught > 150) return fxConst(1);
    if (caught > 30) return fxConst(0.5);
    return 0;
}

std::vector<BallChance> chancesGen4(const GameData& d, const CatchInput& in, const BattleData& b, int level, int maxHp,
                                    int curHp)
{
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
    std::vector<BallChance> out;
    for (const Ball& ball : balls)
    {
        BallChance c;
        c.item = ball.item;
        c.key = ball.key;
        c.name = itemName(d, ball.item, ball.key);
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

// Gen 5: Bälle, die man in S2/W2 im normalen Kampf werfen kann (ohne Safari-, Sport-, Park- und Traumball –
// der Traumball taucht nur im Wald der Träume auf und fängt dort immer). Faktoren aus GetBallCaptureMod.
std::vector<BallChance> chancesGen5(const GameData& d, const CatchInput& in, const BattleData& b, int level, int maxHp,
                                    int curHp)
{
    const bool waterBug = hasType(b.types, d, "water") || hasType(b.types, d, "bug");
    const int turnCount = std::max(0, in.turn - 1);   // flow->turnCount: 0 in der ersten Runde
    const int64_t nest = level < 30 ? std::min(40, 41 - level) * FX_ONE / 10 : FX_ONE;
    const int64_t timer = std::min(fxConst(4), turnCount * fxConst(0.3) + FX_ONE);
    struct Ball { int item; const char* key; int64_t fx; const char* note; };
    const Ball balls[] = {
        {4, "poke-ball", FX_ONE, ""},
        {3, "great-ball", fxConst(1.5), ""},
        {2, "ultra-ball", fxConst(2), ""},
        {1, "master-ball", 0, "fängt immer"},
        {6, "net-ball", waterBug ? fxConst(3) : FX_ONE, "×3 bei Wasser/Käfer"},
        {7, "dive-ball", in.diving ? fxConst(3.5) : FX_ONE, "×3,5 beim Surfen und Angeln"},
        {8, "nest-ball", nest, "stärker bei niedrigem Level (bis Lv. 29)"},
        {9, "repeat-ball", in.caughtBefore ? fxConst(3) : FX_ONE, "×3, wenn schon gefangen"},
        {10, "timer-ball", timer, "+0,3 je Runde, max. ×4"},
        {11, "luxury-ball", FX_ONE, ""},
        {12, "premier-ball", FX_ONE, ""},
        {13, "dusk-ball", in.darkOrCave ? fxConst(3.5) : FX_ONE, "×3,5 nachts und in Höhlen"},
        {14, "heal-ball", FX_ONE, ""},
        {15, "quick-ball", in.firstTurn ? fxConst(5) : FX_ONE, "×5 in der ersten Runde"},
    };
    std::vector<BallChance> out;
    for (const Ball& ball : balls)
    {
        BallChance c;
        c.item = ball.item;
        c.key = ball.key;
        c.name = itemName(d, ball.item, ball.key);
        c.note = ball.note;
        if (ball.item == 1)
        {
            c.multiplier = 255;
            c.probability = 1.0;   // Meisterball
        }
        else
        {
            c.multiplier = double(ball.fx) / FX_ONE;
            c.probability = catchProbabilityGen5(b.catchRate, int(ball.fx), maxHp, curHp, in.status, in.darkGrass,
                                                 in.dexCaught);
        }
        c.throwsFor90 = throwsNeeded(c.probability, 0.9);
        out.push_back(std::move(c));
    }
    return out;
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

double catchProbabilityGen5(int catchRate, int ballFx, int maxHp, int curHp, CatchStatus status, bool darkGrass,
                            int dexCaught, double* criticalChance)
{
    // CheckBallCapture: Wert = (3·maxKP − 2·KP) [× dunkles Gras] × Fangrate × Ball ÷ (3·maxKP) × Status
    const int64_t hp3 = int64_t(std::max(1, maxHp)) * 3;
    int64_t value = (hp3 - 2 * int64_t(std::clamp(curHp, 1, maxHp))) * FX_ONE;
    if (darkGrass)
        value = fxMul(value, darkGrassMod(dexCaught));
    value *= catchRate;
    value = fxMul(value, ballFx) / hp3;
    if (status == CatchStatus::SleepFreeze)
        value = fxMul(value, fxConst(2.5));
    else if (status == CatchStatus::Other)
        value = fxMul(value, fxConst(1.5));
    // (Pass-Kraft „Fangen“ aus dem Kontaktclub nicht berücksichtigt)

    // Kritischer Fang: Zufall 0…255 < (min(Wert, 255) × Faktor ÷ 6) – dann nur eine Schüttel-Prüfung
    double crit = 0;
    if (const int64_t ratio = criticalRatio(dexCaught))
    {
        const int64_t c = fxMul(std::min(value, 255 * FX_ONE), ratio) / 6;
        crit = double(std::clamp<int64_t>(c >> 12, 0, 256)) / 256.0;
    }
    if (criticalChance)
        *criticalChance = crit;
    if (value >= 255 * FX_ONE)
        return 1.0;
    if (value <= 0)
        return 0.0;
    // Schüttel-Prüfung: Zufall 0…65535 < 65536 ÷ √√(255 ÷ Wert)
    const int64_t b = fxDiv(65536 * FX_ONE, fxSqrt(fxSqrt(fxDiv(255 * FX_ONE, value)))) >> 12;
    const double p = double(std::clamp<int64_t>(b, 0, 65536)) / 65536.0;
    return crit * p + (1 - crit) * p * p * p;
}

int throwsNeeded(double p, double target)
{
    if (p >= 1) return 1;
    if (p <= 0) return -1;
    return int(std::ceil(std::log(1 - target) / std::log(1 - p)));
}

std::vector<BallChance> catchChances(const GameData& d, const CatchInput& in)
{
    if (in.species <= 0 || in.species > d.speciesCount())
        return {};
    const SpeciesInfo& s = d.species[in.species];
    const BattleData& b = in.form >= 0 && in.form < int(s.forms.size())
        ? static_cast<const BattleData&>(s.forms[in.form]) : static_cast<const BattleData&>(s);

    const int level = std::max(1, in.level);
    const int maxHp = estimateMaxHp(b.stats[0], level);
    int curHp = in.falseSwipe ? 1 : std::max(1, int(std::lround(maxHp * in.hpPercent / 100.0)));
    curHp = std::min(curHp, maxHp);
    return d.generation >= 5 ? chancesGen5(d, in, b, level, maxHp, curHp) : chancesGen4(d, in, b, level, maxHp, curHp);
}

std::vector<CatchCondition> catchConditions(const GameData& d)
{
    const bool gen5 = d.generation >= 5;
    std::vector<CatchCondition> out = {
        {"firstTurn", "Erste Runde", itemName(d, 15, "Flottball") + (gen5 ? " ×5" : " ×4")},
        {"dark", "Nachts oder in einer Höhle", itemName(d, 13, "Finsterball") + " ×3,5"},
        {"diving", gen5 ? "Surfen oder Angeln" : "Surfen, Angeln oder unter Wasser", itemName(d, 7, "Tauchball") + " ×3,5"},
        {"caught", "Schon einmal gefangen", itemName(d, 9, "Wiederball") + " ×3"},
    };
    if (gen5)
        out.push_back({"darkGrass", "Dunkles Gras", "alle Bälle schwächer – je weniger Arten gefangen, desto mehr"});
    return out;
}

std::vector<DexStep> catchDexSteps(const GameData& d)
{
    if (d.generation < 5)
        return {};
    return {{0, "bis 30"}, {31, "31–150"}, {151, "151–300"}, {301, "301–450"}, {451, "451–600"}, {601, "über 600"}};
}

} // namespace nuzlocke
