// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Übertragung von Hub DamageCalc/app.js calculate() und DamageCalc/mechanics.js für Gen 4 und 5. Absichtlich mit
// double + floor wie in JavaScript gerechnet, damit jede Rundung genau gleich ausfällt.

#include "nuzlocke/core/damage_calc.h"
#include "nuzlocke/core/game_data.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>

namespace nuzlocke {

namespace {

// Fähigkeiten mit Wirkung im Rechner (Hub ABILITY_FX bis Gen 5; gen = ab dieser Generation)
struct AbilityFx { const char* key; int gen; const char* pinch; const char* immune; const char* speed; };
const AbilityFx ABILITY_FX[] = {
    {"huge-power", 3, "", "", ""}, {"pure-power", 3, "", "", ""}, {"hustle", 3, "", "", ""}, {"guts", 3, "", "", ""},
    {"adaptability", 4, "", "", ""}, {"technician", 4, "", "", ""}, {"solar-power", 4, "", "", ""},
    {"tinted-lens", 4, "", "", ""},
    {"overgrow", 3, "grass", "", ""}, {"blaze", 3, "fire", "", ""}, {"torrent", 3, "water", "", ""}, {"swarm", 3, "bug", "", ""},
    {"levitate", 3, "", "ground", ""}, {"flash-fire", 3, "", "fire", ""}, {"volt-absorb", 3, "", "electric", ""},
    {"water-absorb", 3, "", "water", ""}, {"motor-drive", 4, "", "electric", ""}, {"dry-skin", 4, "", "water", ""},
    {"lightning-rod", 5, "", "electric", ""}, {"storm-drain", 5, "", "water", ""}, {"sap-sipper", 5, "", "grass", ""},
    {"thick-fat", 3, "", "", ""}, {"heatproof", 4, "", "", ""}, {"filter", 4, "", "", ""}, {"solid-rock", 4, "", "", ""},
    {"multiscale", 5, "", "", ""}, {"wonder-guard", 3, "", "", ""},
    {"swift-swim", 3, "", "", "rain"}, {"chlorophyll", 3, "", "", "sun"},
};

const AbilityFx* fx(const std::string& key, int gen)
{
    for (const AbilityFx& f : ABILITY_FX)
        if (key == f.key)
            return f.gen <= gen ? &f : nullptr;
    return nullptr;
}

// Psychoschock & Co. (Gen 5): Spezial-Attacke, trifft aber die Verteidigung (pokebw2 HandlerPsyshock)
bool hitsDefense(const std::string& move, int gen)
{
    return gen >= 5 && (move == "psyshock" || move == "psystrike" || move == "secret-sword");
}

// Typ-Reihenfolge der Typentabelle im Spiel: Gen 2–4 rechnen zwei Typen in dieser Reihenfolge (nach jedem abgerundet)
const char* TABLE_ORDER[] = {"normal", "fire", "water", "electric", "grass", "ice", "fighting", "poison", "ground",
                             "flying", "psychic", "bug", "rock", "ghost", "dragon", "dark", "steel"};
int tableIndex(const std::string& key)
{
    for (int i = 0; i < int(std::size(TABLE_ORDER)); i++)
        if (key == TABLE_ORDER[i])
            return i;
    return -1;
}

std::string typeKey(const GameData& d, int t) { return t >= 0 && t < int(d.types.size()) ? d.types[t].key : ""; }

std::vector<double> typeEffs(const GameData& d, int moveType, std::vector<int> defTypes, int gen)
{
    std::vector<int> types;
    for (int t : defTypes)
        if (std::find(types.begin(), types.end(), t) == types.end())
            types.push_back(t);
    if (gen <= 4 && types.size() == 2 && tableIndex(typeKey(d, types[0])) > tableIndex(typeKey(d, types[1])))
        std::swap(types[0], types[1]);
    std::vector<double> out;
    for (int t : types)
        out.push_back(moveType >= 0 && moveType < int(d.typeChart.size()) && t >= 0 && t < int(d.typeChart.size())
                      ? d.typeChart[moveType][t] : 1.0);
    return out;
}

double product(const std::vector<double>& v)
{
    double p = 1;
    for (double x : v) p *= x;
    return p;
}

// Rundung ab Gen 5 (FixedRound): x,5 wird abgerundet
double pokeRound(double x)
{
    const double frac = x - std::floor(x);
    return frac > 0.5 ? std::ceil(x) : std::floor(x);
}

// Bis Gen 4: Modifikatoren nacheinander, jedes Mal abgerundet; ab Gen 5 als Kette in 4096steln. Mindestens 1.
int applyMods(int value, const std::vector<double>& mods, int gen)
{
    if (mods.empty())
        return value;
    if (gen >= 5)
        return std::max(1, int(pokeRound(value * double(chainMods(mods)) / 4096)));
    double v = value;
    for (double m : mods)
        v = std::floor(v * m);
    return std::max(1, int(v));
}

struct RollParams
{
    int gen = 4;
    int level = 50, power = 0, atk = 1, def = 1;
    bool physical = true, stab = false, crit = false, burn = false, screens = false, explosion = false, lifeOrb = false;
    double stabMod = 1.5;
    std::vector<double> effs, finalMods;
    std::string weather, moveType;
};

double weatherFactor(const RollParams& p)
{
    if (p.weather.empty()) return 1;
    if ((p.weather == "sun" && p.moveType == "fire") || (p.weather == "rain" && p.moveType == "water")) return 1.5;
    if ((p.weather == "sun" && p.moveType == "water") || (p.weather == "rain" && p.moveType == "fire")) return 0.5;
    return 1;
}

// mechanics.js rollsGen5: Basis +2 → Wetter → Volltreffer ×2 → Zufall → STAB → Typ → Verbrennung → Kette (Schild …)
std::vector<int> rollsGen5(const RollParams& p)
{
    double d = std::floor(std::floor(std::floor(2.0 * p.level / 5 + 2) * p.power * p.atk / p.def) / 50) + 2;
    const double w = weatherFactor(p);
    if (w != 1) d = pokeRound(d * w);
    if (p.crit) d = std::floor(d * 2);
    const double eff = product(p.effs);
    std::vector<double> mods;
    if (p.screens && !p.crit) mods.push_back(0.5);
    mods.insert(mods.end(), p.finalMods.begin(), p.finalMods.end());
    const int fin = chainMods(mods);
    std::vector<int> rolls;
    for (int r = 85; r <= 100; r++)
    {
        double x = std::floor(d * r / 100);
        if (p.stab) x = pokeRound(x * p.stabMod);
        x = std::floor(x * eff);
        if (p.burn && p.physical) x = std::floor(x / 2);
        x = fin == 4096 ? std::max(1.0, x) : std::max(1.0, pokeRound(x * fin / 4096));
        rolls.push_back(int(x));
    }
    return rolls;
}

// mechanics.js rollsGen4 (bzw. rollsGen5)
std::vector<int> damageRolls(const RollParams& p)
{
    if (std::any_of(p.effs.begin(), p.effs.end(), [](double e) { return e == 0; }))
        return std::vector<int>(16, 0);
    if (p.gen >= 5)
        return rollsGen5(p);
    const double df = p.explosion ? std::floor(p.def / 2.0) : p.def;
    double d = std::floor(std::floor(std::floor(2.0 * p.level / 5 + 2) * p.power * p.atk / 50) / df);
    if (p.burn && p.physical) d = std::floor(d / 2);
    if (p.screens && !p.crit) d = std::floor(d / 2);
    const double w = weatherFactor(p);
    if (w != 1) d = std::floor(d * w);
    d += 2;
    if (p.crit) d *= 2;
    if (p.lifeOrb) d = std::floor(d * 1.3);
    std::vector<int> rolls;
    for (int r = 85; r <= 100; r++)
    {
        double x = std::floor(d * r / 100);
        if (p.stab) x = std::floor(x * p.stabMod);
        for (double e : p.effs) x = std::floor(x * e);
        for (double m : p.finalMods) x = std::floor(x * m);
        rolls.push_back(std::max(1, int(x)));
    }
    return rolls;
}

// Wesen: Nr./5 steigt, Nr.%5 sinkt – in der Reihenfolge Ang, Vert, Init, SpAng, SpVert (Stat-Index 1, 2, 5, 3, 4)
int natureSign(int nature, int statIndex)
{
    static const int ORDER[5] = {1, 2, 5, 3, 4};
    const int up = ORDER[(nature / 5) % 5], down = ORDER[nature % 5];
    if (up == down) return 0;
    return statIndex == up ? 1 : statIndex == down ? -1 : 0;
}

int speedOf(int raw, int stage, bool scarf, bool twice, bool paralyzed)
{
    double s = applyStage(raw, stage);
    if (scarf) s = std::floor(s * 1.5);
    if (twice) s *= 2;
    if (paralyzed) s = std::floor(s * 0.25);
    return std::max(1, int(s));
}

const BattleData& battleData(const SpeciesInfo& s, int form)
{
    return form >= 0 && form < int(s.forms.size()) ? static_cast<const BattleData&>(s.forms[form])
                                                    : static_cast<const BattleData&>(s);
}

int itemGen(const std::string& key)
{
    for (const DamageItem& it : damageItems())
        if (key == it.key) return it.gen;
    return 99;   // unbekannt → keine Wirkung
}

bool canEvolve(const GameData& d, int species)
{
    return species > 0 && species <= d.speciesCount() && !d.species[size_t(species)].evolutions.empty();
}

} // namespace

const std::vector<DamageItem>& damageItems()
{
    // Hub ITEMS bis Gen 5 (ohne Offensivweste), deutsche Namen wie im Hub; dazu die Juwelen (Gen 5, nicht im Hub)
    static const std::vector<DamageItem> ITEMS = {
        {"choice-band", "Wahlband", true, false, {}},
        {"choice-specs", "Wahlglas", true, false, {}},
        {"choice-scarf", "Wahlschal", true, true, {}},
        {"life-orb", "Leben-Orb", true, false, {}},
        {"expert-belt", "Expertengurt", true, false, {}},
        {"muscle-band", "Muskelband", true, false, {}},
        {"wise-glasses", "Schlauglas", true, false, {}},
        {"type-boost", "Typ-Item zur Attacke (z. B. Holzkohle)", true, false, {}},
        {"gem", "Juwel zur Attacke (z. B. Feuerjuwel)", true, false, {}, 5},
        {"light-ball", "Kugelblitz", true, false, {25}},
        {"thick-club", "Kampfknochen", true, false, {104, 105}},
        {"resist-berry", "Resistenz-Beere zur Attacke", false, true, {}},
        {"eviolite", "Evolith", false, true, {}, 5},
        {"metal-powder", "Metallstaub", false, true, {132}},
    };
    return ITEMS;
}

bool damageItemUsable(const GameData& d, const DamageItem& it, int species)
{
    if (it.gen > d.generation)
        return false;
    if (!it.onlySpecies.empty() && std::find(it.onlySpecies.begin(), it.onlySpecies.end(), species) == it.onlySpecies.end())
        return false;
    return std::string(it.key) != "eviolite" || canEvolve(d, species);
}

bool abilityHasEffect(const std::string& key, int gen) { return fx(key, gen) != nullptr; }
std::string abilityPinchType(const std::string& key, int gen)
{
    const AbilityFx* f = fx(key, gen);
    return f ? f->pinch : "";
}

int chainMods(const std::vector<double>& mods)
{
    // wie FX_Mul im Spiel: M = (M · m + 2048) >> 12, m in 4096steln
    int64_t m = 4096;
    for (double x : mods)
        m = (m * int64_t(std::llround(x * 4096)) + 2048) >> 12;
    return int(m);
}

int calcStat(int base, int iv, int ev, int level, int natureSign)
{
    const int raw = (2 * base + iv + ev / 4) * level / 100 + 5;
    if (natureSign > 0) return raw * 110 / 100;
    if (natureSign < 0) return raw * 90 / 100;
    return raw;
}

int calcHp(int base, int iv, int ev, int level)
{
    if (base == 1) return 1;   // Ninjatom
    return (2 * base + iv + ev / 4) * level / 100 + level + 10;
}

int applyStage(int stat, int stage)
{
    const int s = std::max(-6, std::min(6, stage));
    if (!s) return stat;
    return s > 0 ? int(std::floor(stat * (2.0 + s) / 2)) : int(std::floor(stat * 2.0 / (2 - s)));
}

KoInfo koChance(const std::vector<int>& rolls, int hp, const std::vector<int>& first, int maxHits)
{
    KoInfo out;
    if (!hp || rolls.empty() || first.empty() || std::max(rolls.back(), first.back()) <= 0)
        return out;
    std::map<int, double> dist{{0, 1.0}};
    for (int hits = 1; hits <= maxHits; hits++)
    {
        const std::vector<int>& list = hits == 1 ? first : rolls;
        if (first[0] + rolls[0] * (hits - 1) >= hp)
        {
            out.hits = hits;
            out.chance = 1;
            break;
        }
        std::map<int, double> next;
        for (const auto& [sum, pr] : dist)
            for (int r : list)
                next[std::min(hp, sum + r)] += pr / double(list.size());
        dist = std::move(next);
        const double ko = dist.count(hp) ? dist[hp] : 0;
        if (ko > 0)
        {
            out.hits = hits;
            out.chance = std::min(1.0, ko);
            break;
        }
    }
    if (rolls[0] > 0)
        out.sureHits = first[0] >= hp ? 1 : 1 + int(std::ceil(double(hp - first[0]) / rolls[0]));
    return out;
}

DamageStats damageStats(const GameData& d, int move)
{
    DamageStats st;
    if (move <= 0 || move >= int(d.moves.size()))
        return st;
    const MoveInfo& mv = d.moves[size_t(move)];
    const int gen = d.generation >= 5 ? 5 : 4;
    st.foeAttack = gen >= 5 && mv.key == "foul-play";
    st.physicalDefense = mv.category == MoveCategory::Physical || hitsDefense(mv.key, gen);
    return st;
}

DamageResult calculateDamage(const GameData& d, const DamageInput& in)
{
    DamageResult r;
    const int gen = d.generation >= 5 ? 5 : 4;
    if (in.atk.species <= 0 || in.atk.species > d.speciesCount() || in.def.species <= 0 || in.def.species > d.speciesCount()
        || in.move <= 0 || in.move >= int(d.moves.size()))
    {
        r.message = "Angreifer, Attacke und Verteidiger wählen.";
        return r;
    }
    const MoveInfo& mv = d.moves[in.move];
    if (mv.category == MoveCategory::Status)
    {
        r.message = "Status-Attacke – macht keinen direkten Schaden.";
        return r;
    }
    static const std::map<std::string, int> FIXED = {{"dragon-rage", 40}, {"sonic-boom", 20}, {"seismic-toss", -1}, {"night-shade", -1}};
    int power = in.powerOverride > 0 ? in.powerOverride : mv.power;
    const bool fixed = in.powerOverride <= 0 && FIXED.count(mv.key);
    if (!power && !fixed)
    {
        r.message = "Diese Attacke hat eine variable Stärke – bitte die Stärke eintragen.";
        return r;
    }

    const BattleData& A = battleData(d.species[in.atk.species], in.atk.form);
    const BattleData& D = battleData(d.species[in.def.species], in.def.form);
    const DamageSide& a = in.atk;
    const DamageSide& b = in.def;

    // Statuswerte (statsOf)
    const int saAtk = calcStat(A.stats[1], a.iv[1], a.ev[1], a.level, natureSign(a.nature, 1));
    const int saSpa = calcStat(A.stats[3], a.iv[3], a.ev[3], a.level, natureSign(a.nature, 3));
    const int saSpe = calcStat(A.stats[5], a.iv[5], a.ev[5], a.level, natureSign(a.nature, 5));
    const int sdHp = calcHp(D.stats[0], b.iv[0], b.ev[0], b.level);
    const int sdDef = calcStat(D.stats[2], b.iv[2], b.ev[2], b.level, natureSign(b.nature, 2));
    const int sdSpd = calcStat(D.stats[4], b.iv[4], b.ev[4], b.level, natureSign(b.nature, 4));
    const int sdSpe = calcStat(D.stats[5], b.iv[5], b.ev[5], b.level, natureSign(b.nature, 5));

    const bool physical = mv.category == MoveCategory::Physical;
    // Gen 5: Schmarotzer nimmt Angriff und Angriffs-Stufe des Ziels, Psychoschock & Co. die Verteidigung des Ziels
    const DamageStats uses = damageStats(d, in.move);
    const bool foulPlay = uses.foeAttack;
    const bool defPhysical = uses.physicalDefense;
    const int rawAtk = foulPlay ? calcStat(D.stats[1], b.iv[1], b.ev[1], b.level, natureSign(b.nature, 1))
                     : physical ? saAtk : saSpa;
    const int rawDef = defPhysical ? sdDef : sdSpd;
    const int stA = foulPlay ? b.stageAtk : physical ? a.stageAtk : a.stageSpA;
    const int stD = defPhysical ? b.stageDef : b.stageSpD;
    const int atk = applyStage(rawAtk, stA);
    const int def = applyStage(rawDef, stD);
    const int hpCur = in.defHpPercent >= 100 ? sdHp
                    : std::max(1, std::min(sdHp, int(std::lround(sdHp * in.defHpPercent / 100.0))));

    // Fähigkeiten und Items
    const std::string aAb = fx(a.ability, gen) ? a.ability : "";
    const std::string dAb = fx(b.ability, gen) ? b.ability : "";
    const std::string aIt = itemGen(a.item) <= gen ? a.item : "";
    // Evolith wirkt nur bei Pokémon, die sich noch entwickeln können (pokebw2 HandlerEviolite: CheckEvolution)
    const std::string dIt = itemGen(b.item) <= gen && (b.item != "eviolite" || canEvolve(d, b.species)) ? b.item : "";
    const std::string weatherNow = in.weather == Weather::Sun ? "sun" : in.weather == Weather::Rain ? "rain" : "";
    const std::string mType = typeKey(d, mv.type);

    // Initiative (speedInfo)
    auto speedDouble = [&](const std::string& ab) { const AbilityFx* f = fx(ab, gen); return f && !weatherNow.empty() && weatherNow == f->speed; };
    r.speedAtk = speedOf(saSpe, a.stageSpe, aIt == "choice-scarf", speedDouble(aAb), a.paralyzed);
    r.speedDef = speedOf(sdSpe, b.stageSpe, dIt == "choice-scarf", speedDouble(dAb), b.paralyzed);
    r.priority = mv.priority;
    r.hp = sdHp;
    r.hpCur = hpCur;
    r.physical = physical;

    std::vector<double> effs = typeEffs(d, mv.type, D.types, gen);
    if (fixed)
    {
        const bool immune = product(effs) == 0;
        const int lv = FIXED.at(mv.key) < 0 ? a.level : FIXED.at(mv.key);
        const int dmg = immune ? 0 : lv;
        r.ok = true;
        r.fixed = dmg;
        r.rolls = r.crits = r.later = r.laterCrits = std::vector<int>(16, dmg);
        r.eff = immune ? 0 : product(effs);
        r.atk = atk;
        r.def = def;
        r.ko = koChance(r.later, hpCur, r.rolls);
        r.koCrit = r.ko;
        return r;
    }

    const bool fireIce = mType == "fire" || mType == "ice";
    const bool pinch = !aAb.empty() && fx(aAb, gen)->pinch == mType && in.pinch;
    const bool statused = in.burn || a.paralyzed;
    // Immun durch Fähigkeit (Schwebe, Absorber …) bzw. Wunderwache: nur sehr effektive Attacken treffen
    if (!dAb.empty() && fx(dAb, gen)->immune == mType) r.immuneBy = dAb;
    if (dAb == "wonder-guard" && product(effs) <= 1) r.immuneBy = dAb;
    if (!r.immuneBy.empty()) effs = {0};
    const double eff = product(effs);

    // Gen 5: Muskelband/Schlauglas wie im Spiel 110 × 4096 ÷ 100 = 4505 (der Hub rechnet mit 1,1 = 4506)
    const double tenPercent = gen >= 5 ? 4505.0 / 4096 : 1.1;
    std::vector<double> bpMods, atkMods, defMods, finalMods, firstOnly, firstBp;
    if (aAb == "technician" && power <= 60) bpMods.push_back(1.5);
    if (pinch && gen <= 4) bpMods.push_back(1.5);
    if (dAb == "heatproof" && mType == "fire") bpMods.push_back(0.5);
    if (dAb == "thick-fat" && gen == 4 && fireIce) bpMods.push_back(0.5);
    if (dAb == "dry-skin" && mType == "fire") bpMods.push_back(1.25);
    if (aIt == "type-boost") bpMods.push_back(1.2);
    if (aIt == "muscle-band" && physical) bpMods.push_back(tenPercent);
    if (aIt == "wise-glasses" && !physical) bpMods.push_back(tenPercent);
    // Juwel: ×1,5 auf die Stärke, wird dabei verbraucht – wirkt nur beim ersten Treffer
    if (aIt == "gem")
    {
        firstBp = bpMods;
        firstBp.push_back(1.5);
        r.firstOnly.push_back("Juwel");
    }

    if (physical && (aAb == "huge-power" || aAb == "pure-power")) atkMods.push_back(2);
    if (physical && aAb == "hustle") atkMods.push_back(1.5);
    if (physical && aAb == "guts" && statused) atkMods.push_back(1.5);
    if (pinch && gen >= 5) atkMods.push_back(1.5);
    if (!physical && aAb == "solar-power" && weatherNow == "sun") atkMods.push_back(1.5);
    if (dAb == "thick-fat" && gen != 4 && fireIce) atkMods.push_back(0.5);
    if (physical && aIt == "choice-band") atkMods.push_back(1.5);
    if (!physical && aIt == "choice-specs") atkMods.push_back(1.5);
    if (aIt == "light-ball") atkMods.push_back(2);
    if (physical && aIt == "thick-club") atkMods.push_back(2);

    if (dIt == "eviolite") defMods.push_back(1.5);
    if (defPhysical && dIt == "metal-powder") defMods.push_back(2);

    if ((dAb == "filter" || dAb == "solid-rock") && eff > 1) finalMods.push_back(0.75);
    if (aIt == "expert-belt" && eff > 1) finalMods.push_back(1.2);
    if (aAb == "tinted-lens" && eff > 0 && eff < 1) finalMods.push_back(2);
    if (aIt == "life-orb" && gen >= 5) finalMods.push_back(5324.0 / 4096);
    if (dIt == "resist-berry" && eff > 1)
    {
        firstOnly.push_back(0.5);
        r.firstOnly.push_back("Resistenz-Beere");
    }
    if (dAb == "multiscale" && hpCur == sdHp)
    {
        firstOnly.push_back(0.5);
        r.firstOnly.push_back("Multischuppe");
    }

    const int basePower = power;
    power = applyMods(basePower, bpMods, gen);
    const int stagedAtk = applyMods(atk, atkMods, gen);
    const int stagedDef = applyMods(def, defMods, gen);
    r.stab = std::find(A.types.begin(), A.types.end(), mv.type) != A.types.end();

    RollParams p;
    p.gen = gen;
    p.level = a.level;
    p.power = power;
    p.atk = stagedAtk;
    p.def = stagedDef;
    p.physical = physical;
    p.stab = r.stab;
    p.effs = effs;
    p.burn = in.burn && aAb != "guts";
    p.screens = in.screens && mv.key != "brick-break";
    p.weather = weatherNow;
    p.moveType = mType;
    p.explosion = gen <= 4 && (mv.key == "explosion" || mv.key == "self-destruct");
    p.stabMod = aAb == "adaptability" ? 2 : 1.5;
    p.lifeOrb = gen == 4 && aIt == "life-orb";
    p.finalMods = finalMods;

    // Volltreffer: ab Gen 3 zählen nur die für den Angreifer guten Stufen
    RollParams cp = p;
    cp.crit = true;
    cp.atk = applyMods(applyStage(rawAtk, std::max(0, stA)), atkMods, gen);
    cp.def = applyMods(applyStage(rawDef, std::min(0, stD)), defMods, gen);

    r.later = damageRolls(p);
    r.laterCrits = damageRolls(cp);
    if (!firstOnly.empty() || !firstBp.empty())
    {
        RollParams fp = p, fcp = cp;
        fp.finalMods.insert(fp.finalMods.end(), firstOnly.begin(), firstOnly.end());
        fcp.finalMods = fp.finalMods;
        if (!firstBp.empty())
            fp.power = fcp.power = applyMods(basePower, firstBp, gen);
        r.rolls = damageRolls(fp);
        r.crits = damageRolls(fcp);
    }
    else
    {
        r.rolls = r.later;
        r.crits = r.laterCrits;
    }

    r.ok = true;
    r.eff = eff;
    r.power = power;
    r.atk = stagedAtk;
    r.def = stagedDef;
    r.ko = koChance(r.later, hpCur, r.rolls);
    r.koCrit = koChance(r.laterCrits, hpCur, r.crits);
    return r;
}

} // namespace nuzlocke
