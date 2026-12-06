// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Übertragung von Hub DamageCalc/app.js calculate() und DamageCalc/mechanics.js für Gen 4. Absichtlich mit
// double + floor wie in JavaScript gerechnet, damit jede Rundung genau gleich ausfällt.

#include "nuzlocke/core/damage_calc.h"
#include "nuzlocke/core/game_data.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace nuzlocke {

namespace {

constexpr int GEN = 4;

// Fähigkeiten mit Wirkung im Rechner (Hub ABILITY_FX, nur bis Gen 4)
struct AbilityFx { const char* key; const char* pinch; const char* immune; const char* speed; };
const AbilityFx ABILITY_FX[] = {
    {"huge-power", "", "", ""}, {"pure-power", "", "", ""}, {"hustle", "", "", ""}, {"guts", "", "", ""},
    {"adaptability", "", "", ""}, {"technician", "", "", ""}, {"solar-power", "", "", ""}, {"tinted-lens", "", "", ""},
    {"overgrow", "grass", "", ""}, {"blaze", "fire", "", ""}, {"torrent", "water", "", ""}, {"swarm", "bug", "", ""},
    {"levitate", "", "ground", ""}, {"flash-fire", "", "fire", ""}, {"volt-absorb", "", "electric", ""},
    {"water-absorb", "", "water", ""}, {"motor-drive", "", "electric", ""}, {"dry-skin", "", "water", ""},
    {"thick-fat", "", "", ""}, {"heatproof", "", "", ""}, {"filter", "", "", ""}, {"solid-rock", "", "", ""},
    {"wonder-guard", "", "", ""}, {"swift-swim", "", "", "rain"}, {"chlorophyll", "", "", "sun"},
};

const AbilityFx* fx(const std::string& key)
{
    for (const AbilityFx& f : ABILITY_FX)
        if (key == f.key)
            return &f;
    return nullptr;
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

std::vector<double> typeEffs(const GameData& d, int moveType, std::vector<int> defTypes)
{
    std::vector<int> types;
    for (int t : defTypes)
        if (std::find(types.begin(), types.end(), t) == types.end())
            types.push_back(t);
    if (types.size() == 2 && tableIndex(typeKey(d, types[0])) > tableIndex(typeKey(d, types[1])))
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

// Bis Gen 4: Modifikatoren nacheinander, jedes Mal abgerundet, mindestens 1
int applyMods(int value, const std::vector<double>& mods)
{
    if (mods.empty())
        return value;
    double v = value;
    for (double m : mods)
        v = std::floor(v * m);
    return std::max(1, int(v));
}

struct RollParams
{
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

// mechanics.js rollsGen4
std::vector<int> damageRolls(const RollParams& p)
{
    if (std::any_of(p.effs.begin(), p.effs.end(), [](double e) { return e == 0; }))
        return std::vector<int>(16, 0);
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
        if (key == it.key) return 4;
    return 99;   // unbekannt → keine Wirkung
}

} // namespace

const std::vector<DamageItem>& damageItems()
{
    // Hub ITEMS (nur bis Gen 4), deutsche Namen wie im Hub
    static const std::vector<DamageItem> ITEMS = {
        {"choice-band", "Wahlband", true, false, {}},
        {"choice-specs", "Wahlglas", true, false, {}},
        {"choice-scarf", "Wahlschal", true, true, {}},
        {"life-orb", "Leben-Orb", true, false, {}},
        {"expert-belt", "Expertengurt", true, false, {}},
        {"muscle-band", "Muskelband", true, false, {}},
        {"wise-glasses", "Schlauglas", true, false, {}},
        {"type-boost", "Typ-Item zur Attacke (z. B. Holzkohle)", true, false, {}},
        {"light-ball", "Kugelblitz", true, false, {25}},
        {"thick-club", "Kampfknochen", true, false, {104, 105}},
        {"resist-berry", "Resistenz-Beere zur Attacke", false, true, {}},
        {"metal-powder", "Metallstaub", false, true, {132}},
    };
    return ITEMS;
}

bool abilityHasEffect(const std::string& key) { return fx(key) != nullptr; }
std::string abilityPinchType(const std::string& key)
{
    const AbilityFx* f = fx(key);
    return f ? f->pinch : "";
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

DamageResult calculateDamage(const GameData& d, const DamageInput& in)
{
    DamageResult r;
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
    const int rawAtk = physical ? saAtk : saSpa;
    const int rawDef = physical ? sdDef : sdSpd;
    const int stA = physical ? a.stageAtk : a.stageSpA;
    const int stD = physical ? b.stageDef : b.stageSpD;
    const int atk = applyStage(rawAtk, stA);
    const int def = applyStage(rawDef, stD);
    const int hpCur = in.defHpPercent >= 100 ? sdHp
                    : std::max(1, std::min(sdHp, int(std::lround(sdHp * in.defHpPercent / 100.0))));

    // Fähigkeiten und Items
    const std::string aAb = fx(a.ability) ? a.ability : "";
    const std::string dAb = fx(b.ability) ? b.ability : "";
    const std::string aIt = itemGen(a.item) <= GEN ? a.item : "";
    const std::string dIt = itemGen(b.item) <= GEN ? b.item : "";
    const std::string weatherNow = in.weather == Weather::Sun ? "sun" : in.weather == Weather::Rain ? "rain" : "";
    const std::string mType = typeKey(d, mv.type);

    // Initiative (speedInfo)
    auto speedDouble = [&](const std::string& ab) { const AbilityFx* f = fx(ab); return f && !weatherNow.empty() && weatherNow == f->speed; };
    r.speedAtk = speedOf(saSpe, a.stageSpe, aIt == "choice-scarf", speedDouble(aAb), a.paralyzed);
    r.speedDef = speedOf(sdSpe, b.stageSpe, dIt == "choice-scarf", speedDouble(dAb), b.paralyzed);
    r.priority = mv.priority;
    r.hp = sdHp;
    r.hpCur = hpCur;
    r.physical = physical;

    std::vector<double> effs = typeEffs(d, mv.type, D.types);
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
    const bool pinch = !aAb.empty() && fx(aAb)->pinch == mType && in.pinch;
    const bool statused = in.burn || a.paralyzed;
    // Immun durch Fähigkeit (Schwebe, Absorber …) bzw. Wunderwache: nur sehr effektive Attacken treffen
    if (!dAb.empty() && fx(dAb)->immune == mType) r.immuneBy = dAb;
    if (dAb == "wonder-guard" && product(effs) <= 1) r.immuneBy = dAb;
    if (!r.immuneBy.empty()) effs = {0};
    const double eff = product(effs);

    std::vector<double> bpMods, atkMods, defMods, finalMods, firstOnly;
    if (aAb == "technician" && power <= 60) bpMods.push_back(1.5);
    if (pinch) bpMods.push_back(1.5);
    if (dAb == "heatproof" && mType == "fire") bpMods.push_back(0.5);
    if (dAb == "thick-fat" && fireIce) bpMods.push_back(0.5);
    if (dAb == "dry-skin" && mType == "fire") bpMods.push_back(1.25);
    if (aIt == "type-boost") bpMods.push_back(1.2);
    if (aIt == "muscle-band" && physical) bpMods.push_back(1.1);
    if (aIt == "wise-glasses" && !physical) bpMods.push_back(1.1);

    if (physical && (aAb == "huge-power" || aAb == "pure-power")) atkMods.push_back(2);
    if (physical && aAb == "hustle") atkMods.push_back(1.5);
    if (physical && aAb == "guts" && statused) atkMods.push_back(1.5);
    if (!physical && aAb == "solar-power" && weatherNow == "sun") atkMods.push_back(1.5);
    if (physical && aIt == "choice-band") atkMods.push_back(1.5);
    if (!physical && aIt == "choice-specs") atkMods.push_back(1.5);
    if (aIt == "light-ball") atkMods.push_back(2);
    if (physical && aIt == "thick-club") atkMods.push_back(2);

    if (physical && dIt == "metal-powder") defMods.push_back(2);

    if ((dAb == "filter" || dAb == "solid-rock") && eff > 1) finalMods.push_back(0.75);
    if (aIt == "expert-belt" && eff > 1) finalMods.push_back(1.2);
    if (aAb == "tinted-lens" && eff > 0 && eff < 1) finalMods.push_back(2);
    if (dIt == "resist-berry" && eff > 1)
    {
        firstOnly.push_back(0.5);
        r.firstOnly.push_back("Resistenz-Beere");
    }

    power = applyMods(power, bpMods);
    const int stagedAtk = applyMods(atk, atkMods);
    const int stagedDef = applyMods(def, defMods);
    r.stab = std::find(A.types.begin(), A.types.end(), mv.type) != A.types.end();

    RollParams p;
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
    p.explosion = mv.key == "explosion" || mv.key == "self-destruct";
    p.stabMod = aAb == "adaptability" ? 2 : 1.5;
    p.lifeOrb = aIt == "life-orb";
    p.finalMods = finalMods;

    // Volltreffer: ab Gen 3 zählen nur die für den Angreifer guten Stufen
    RollParams cp = p;
    cp.crit = true;
    cp.atk = applyMods(applyStage(rawAtk, std::max(0, stA)), atkMods);
    cp.def = applyMods(applyStage(rawDef, std::min(0, stD)), defMods);

    r.later = damageRolls(p);
    r.laterCrits = damageRolls(cp);
    if (!firstOnly.empty())
    {
        RollParams fp = p, fcp = cp;
        fp.finalMods.insert(fp.finalMods.end(), firstOnly.begin(), firstOnly.end());
        fcp.finalMods = fp.finalMods;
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
