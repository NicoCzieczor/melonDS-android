// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/game_data.h"

#include <algorithm>
#include <stdexcept>

#include "nuzlocke/third_party/nlohmann/json.hpp"   // JSON-Bibliothek (MIT), eine einzige Header-Datei

namespace nuzlocke {

namespace {

using json = nlohmann::json;

// Fehlende Felder sind erlaubt (Standardwert), falsche Typen nicht → wirft json::exception
template <typename T>
T get(const json& j, const char* key, T fallback = T())
{
    auto it = j.find(key);
    return (it == j.end() || it->is_null()) ? fallback : it->get<T>();
}

std::array<int, 6> six(const json& j, const char* key)
{
    std::array<int, 6> out{};
    auto it = j.find(key);
    if (it != j.end())
        for (size_t i = 0; i < 6 && i < it->size(); i++)
            out[i] = (*it)[i].get<int>();
    return out;
}

void readBattleData(const json& j, BattleData& b)
{
    b.types = get<std::vector<int>>(j, "types");
    b.stats = six(j, "stats");
    b.abilities = get<std::vector<int>>(j, "abilities");
    b.hiddenAbility = get<int>(j, "hidden");
    b.catchRate = get<int>(j, "catchRate");
    b.baseExp = get<int>(j, "baseExp");
    b.evYield = six(j, "evYield");
    b.gender = get<int>(j, "gender");
    b.growth = get<int>(j, "growth");
    b.eggGroups = get<std::vector<int>>(j, "eggGroups");
    b.hatchCycles = get<int>(j, "hatchCycles");
    b.friendship = get<int>(j, "friendship");
    b.heldItems = get<std::vector<int>>(j, "heldItems");
    b.heightDm = get<int>(j, "heightDm");
    b.weightHg = get<int>(j, "weightHg");

    const json& ls = j.at("learnset");
    for (const json& e : ls.at("level"))
        b.learnset.level.emplace_back(e.at(0).get<int>(), e.at(1).get<int>());
    b.learnset.tm = get<std::vector<int>>(ls, "tm");
    b.learnset.tutor = get<std::vector<int>>(ls, "tutor");
    b.learnset.egg = get<std::vector<int>>(ls, "egg");
}

std::vector<NamePair> namePairs(const json& list)
{
    std::vector<NamePair> out;
    for (const json& e : list)
        out.push_back({get<std::string>(e, "key"), get<std::string>(e, "de"), get<std::string>(e, "en")});
    return out;
}

} // namespace

std::unique_ptr<GameData> GameData::fromJson(const std::string& text, std::string* error, const std::string& variant)
{
    try
    {
        const json j = json::parse(text);
        if (get<int>(j, "format") != 1)
            throw std::runtime_error("unbekanntes Datenformat");

        auto d = std::make_unique<GameData>();
        d->game = get<std::string>(j, "game");
        d->gameName = get<std::string>(j, "gameName", d->game);
        d->variant = variant;
        if (auto v = j.find("variants"); v != j.end() && !variant.empty() && v->contains(variant))
            d->gameName = v->at(variant).get<std::string>();
        d->generation = get<int>(j, "generation", 4);
        // Platin-Daten (vor S2/W2 erzeugt) nennen keinen Ordner
        d->spriteBase = get<std::string>(j, "sprites",
            "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/versions/generation-iv/platinum/");
        if (auto e = j.find("evoPlaces"); e != j.end())
            d->evoPlaces = e->get<std::map<std::string, std::string>>();

        for (const json& t : j.at("types"))
            d->types.push_back({get<std::string>(t, "key"), get<std::string>(t, "de"), get<std::string>(t, "en")});
        d->typeChart = j.at("typeChart").get<std::vector<std::vector<double>>>();
        d->eggGroups = namePairs(j.at("eggGroups"));
        d->growthRates = namePairs(j.at("growthRates"));
        d->expTables = j.at("expTables").get<std::vector<std::vector<int>>>();
        if (auto n = j.find("natures"); n != j.end())
            d->natures = namePairs(*n);
        for (const json& m : j.at("machines"))
            d->machines.push_back({get<std::string>(m, "name"), get<int>(m, "move")});
        d->items = namePairs(j.at("items"));

        for (const json& a : j.at("abilities"))
        {
            AbilityInfo info;
            if (!a.is_null())
            {
                info.id = get<int>(a, "id");
                info.key = get<std::string>(a, "key");
                info.de = get<std::string>(a, "de");
                info.en = get<std::string>(a, "en");
                info.descDe = get<std::string>(a, "descDe");
                info.descEn = get<std::string>(a, "descEn");
            }
            d->abilities.push_back(std::move(info));
        }

        for (const json& m : j.at("moves"))
        {
            MoveInfo info;
            if (!m.is_null())
            {
                info.id = get<int>(m, "id");
                info.key = get<std::string>(m, "key");
                info.de = get<std::string>(m, "de");
                info.en = get<std::string>(m, "en");
                info.type = get<int>(m, "type");
                const std::string cat = get<std::string>(m, "cat");
                info.category = cat == "phys" ? MoveCategory::Physical
                              : cat == "spec" ? MoveCategory::Special : MoveCategory::Status;
                info.power = get<int>(m, "power");
                info.varPower = get<bool>(m, "varPower");
                info.accuracy = get<int>(m, "acc");
                info.pp = get<int>(m, "pp");
                info.priority = get<int>(m, "prio");
                info.effect = get<std::string>(m, "effect");
                info.effectChance = get<int>(m, "chance");
                info.contact = get<bool>(m, "contact");
                info.descDe = get<std::string>(m, "descDe");
                info.descEn = get<std::string>(m, "descEn");
            }
            d->moves.push_back(std::move(info));
        }

        if (auto l = j.find("locations"); l != j.end())
            for (const json& lj : *l)
                d->locations.push_back({get<std::string>(lj, "de"), get<std::string>(lj, "en"), get<std::string>(lj, "type"),
                                        get<std::vector<int>>(lj, "locs")});

        for (const json& s : j.at("species"))
        {
            SpeciesInfo info;
            if (!s.is_null())
            {
                info.id = get<int>(s, "id");
                info.de = get<std::string>(s, "de");
                info.en = get<std::string>(s, "en");
                info.categoryDe = get<std::string>(s, "categoryDe");
                info.categoryEn = get<std::string>(s, "categoryEn");
                info.formDe = get<std::string>(s, "formDe");
                info.formEn = get<std::string>(s, "formEn");
                info.femaleSprite = get<bool>(s, "femaleSprite");
                readBattleData(s, info);
                for (const json& e : s.at("evolutions"))
                {
                    Evolution ev;
                    ev.to = get<int>(e, "to");
                    ev.method = get<std::string>(e, "method");
                    ev.level = get<int>(e, "level");
                    ev.item = get<int>(e, "item");
                    ev.move = get<int>(e, "move");
                    ev.species = get<int>(e, "species");
                    ev.beauty = get<int>(e, "beauty");
                    info.evolutions.push_back(std::move(ev));
                }
                if (auto f = s.find("forms"); f != s.end())
                {
                    for (const json& fj : *f)
                    {
                        FormInfo form;
                        form.look = get<bool>(fj, "look");
                        if (form.look)
                        {
                            // Werte der Grundform übernehmen, nur Typen können abweichen
                            static_cast<BattleData&>(form) = static_cast<const BattleData&>(info);
                            if (fj.contains("types"))
                                form.types = get<std::vector<int>>(fj, "types");
                        }
                        else
                            readBattleData(fj, form);
                        form.game = get<int>(fj, "game");
                        form.key = get<std::string>(fj, "key");
                        form.de = get<std::string>(fj, "de");
                        form.en = get<std::string>(fj, "en");
                        form.sprite = get<std::string>(fj, "sprite");
                        form.battleOnly = get<bool>(fj, "battleOnly");
                        info.forms.push_back(std::move(form));
                    }
                }
                if (auto w = s.find("wild"); w != s.end())
                {
                    for (const json& wj : *w)
                    {
                        // nur in einer Edition (S2/W2: "v") – die andere fällt weg, wenn eine gewählt ist
                        const std::string v = get<std::string>(wj, "v");
                        if (!variant.empty() && !v.empty() && v != variant)
                            continue;
                        WildEncounter e;
                        e.season = get<std::string>(wj, "s");
                        e.location = get<int>(wj, "l");
                        e.area = get<std::string>(wj, "a");
                        e.table = get<int>(wj, "t", -1);
                        e.method = get<std::string>(wj, "m");
                        e.percent = get<int>(wj, "p", -1);
                        e.minLevel = get<int>(wj, "min");
                        e.maxLevel = get<int>(wj, "max");
                        info.wild.push_back(std::move(e));
                    }
                }
            }
            d->species.push_back(std::move(info));
        }

        if (auto c = j.find("chars"); c != j.end())
            d->chars = c->get<std::vector<std::string>>();
        if (auto lc = j.find("levelCaps"); lc != j.end())
            for (const json& c : *lc)
                d->levelCaps.push_back({get<int>(c, "cap"), get<std::string>(c, "de"), get<std::string>(c, "en"),
                                        get<std::string>(c, "type"), get<bool>(c, "final")});
        if (auto fs = j.find("fights"); fs != j.end())
            for (const json& f : *fs)
            {
                // Editions-Kämpfe (ORAS: Team Magma / Team Aqua) – die andere Edition fällt weg, wenn eine gewählt ist
                const std::string v = get<std::string>(f, "v");
                if (!variant.empty() && !v.empty() && v != variant)
                    continue;
                auto pair = [&](const char* key) {
                    auto it = f.find(key);
                    return it == f.end() ? NamePair{} : NamePair{"", get<std::string>(*it, "de"), get<std::string>(*it, "en")};
                };
                Fight x;
                x.key = get<std::string>(f, "key");
                x.cls = get<std::string>(f, "cls");
                x.kind = pair("kind");
                x.altKind = pair("kindAlt");
                x.name = pair("name");
                x.place = pair("place");
                x.rival = get<bool>(f, "rival");
                x.ids = get<std::vector<int>>(f, "ids");
                x.ace = get<int>(f, "ace");
                x.cap = get<int>(f, "cap", -1);
                x.badge = get<int>(f, "badge", -1);
                if (x.cap >= int(d->levelCaps.size()))
                    x.cap = -1;
                if (auto dn = f.find("done"); dn != f.end() && dn->is_object())
                {
                    const std::string kind = get<std::string>(*dn, "kind");
                    x.done.kind = kind == "party" ? StoryMarker::Party : kind == "badge" ? StoryMarker::Badge
                                : kind == "var" ? StoryMarker::Var : kind == "flag" ? StoryMarker::Flag : StoryMarker::None;
                    x.done.id = get<int>(*dn, "id", 0);
                    x.done.min = get<int>(*dn, "min", 1);
                }
                else if (x.badge >= 0)
                    x.done = {StoryMarker::Badge, x.badge, 1};   // ältere Datendatei ohne „done“
                x.sprite = get<std::string>(f, "sprite", "");
                x.altSprite = get<std::string>(f, "spriteAlt", "");
                x.partnerRival = get<bool>(f, "partnerRival", false);
                x.partner = get<std::string>(f, "partner", "");
                d->fights.push_back(std::move(x));
            }
        d->trainerSprites = get<std::string>(j, "trainerSprites", "");
        if (auto bi = j.find("badgeImages"); bi != j.end() && bi->is_array())
            for (size_t i = 0; i < bi->size() && i < d->badgeImages.size(); i++)
                d->badgeImages[i] = (*bi)[i].get<std::string>();
        if (auto ms = j.find("maps"); ms != j.end())
            for (const json& m : *ms)
            {
                const std::string type = get<std::string>(m, "type");
                MapInfo x;
                x.key = get<std::string>(m, "key");
                x.loc = get<int>(m, "loc", 0);
                x.type = type == "outdoors" ? MapInfo::Outdoors : type == "town" ? MapInfo::Town
                       : type == "indoors" ? MapInfo::Indoors : type == "cave" ? MapInfo::Cave
                       : type == "underground" ? MapInfo::Underground : MapInfo::None;
                x.wild = get<bool>(m, "wild");
                d->maps.push_back(std::move(x));
            }
        if (auto pa = j.find("placeAnchors"); pa != j.end())
            for (const json& a : *pa)
                d->placeAnchors.push_back({get<std::string>(a, "name"), get<std::vector<int>>(a, "locs"), get<int>(a, "after", -1)});
        if (auto rs = j.find("routes"); rs != j.end())
            for (const json& r : *rs)
                d->routes.push_back({get<std::string>(r, "name"), get<std::vector<int>>(r, "locs")});
        if (auto m = j.find("metLocations"); m != j.end())
        {
            for (auto it = m->begin(); it != m->end(); ++it)
            {
                std::vector<NamePair> names;
                for (const json& e : it.value())
                    names.push_back({"", get<std::string>(e, "de"), get<std::string>(e, "en")});
                d->metLocationTables.emplace_back(std::stoi(it.key()), std::move(names));
            }
            std::sort(d->metLocationTables.begin(), d->metLocationTables.end(),
                      [](const auto& a, const auto& b) { return a.first > b.first; });
        }

        // Plausibilität: Typentabelle quadratisch, Nummern passen zur Position
        const size_t nt = d->types.size();
        if (d->typeChart.size() != nt)
            throw std::runtime_error("Typentabelle passt nicht zur Typenliste");
        for (const auto& row : d->typeChart)
            if (row.size() != nt)
                throw std::runtime_error("Typentabelle ist nicht quadratisch");
        for (size_t i = 1; i < d->species.size(); i++)
            if (d->species[i].id != int(i))
                throw std::runtime_error("Pokémon-Nummer " + std::to_string(i) + " steht an falscher Stelle");
        for (size_t i = 1; i < d->moves.size(); i++)
            if (d->moves[i].id != int(i))
                throw std::runtime_error("Attacken-Nummer " + std::to_string(i) + " steht an falscher Stelle");
        for (const SpeciesInfo& s : d->species)
            for (size_t i = 0; i < s.forms.size(); i++)
                if (s.forms[i].game != int(i) + 1)
                    throw std::runtime_error("Formen von Nr. " + std::to_string(s.id) + " nicht in Spiel-Reihenfolge");

        return d;
    }
    catch (const std::exception& e)
    {
        if (error)
            *error = e.what();
        return nullptr;
    }
}

int GameData::formIndex(int sp, int gameForm) const
{
    // forms[i].game == i + 1 (beim Laden geprüft)
    if (sp < 1 || sp >= int(species.size()) || gameForm < 1 || gameForm > int(species[sp].forms.size()))
        return -1;
    return gameForm - 1;
}

const BattleData* GameData::battleData(int sp, int form) const
{
    if (sp < 1 || sp >= int(species.size()))
        return nullptr;
    const SpeciesInfo& s = species[sp];
    return form >= 0 && form < int(s.forms.size()) ? static_cast<const BattleData*>(&s.forms[form]) : &s;
}

int GameData::routeOfLoc(int loc) const
{
    if (loc <= 0)
        return -1;
    for (size_t i = 0; i < routes.size(); i++)
        if (std::find(routes[i].locs.begin(), routes[i].locs.end(), loc) != routes[i].locs.end())
            return int(i);
    return -1;
}

const PlaceAnchor* GameData::anchorOfLoc(int loc) const
{
    if (loc <= 0)
        return nullptr;
    for (const PlaceAnchor& a : placeAnchors)
        if (std::find(a.locs.begin(), a.locs.end(), loc) != a.locs.end())
            return &a;
    return nullptr;
}

const NamePair* GameData::metLocation(int id) const
{
    if (id <= 0)
        return nullptr;
    for (const auto& [first, names] : metLocationTables)
        if (id >= first)
            return id - first < int(names.size()) && !names[id - first].de.empty() ? &names[id - first] : nullptr;
    return nullptr;
}

std::vector<bool> fightsDoneByBadges(const GameData& d, const std::array<bool, 8>& badges, bool champion)
{
    std::vector<bool> done(d.fights.size(), champion);   // Champ-Titel: alle Story-Kämpfe geschafft
    int upTo = 0;
    for (int i = 0; i < int(d.fights.size()); i++)
    {
        const int bit = d.fights[i].badge;
        if (bit >= 0 && bit < 8 && badges[size_t(bit)])
            upTo = i + 1;   // Arena geschafft → alles bis hier auch
    }
    for (int i = 0; i < upTo; i++)
        done[size_t(i)] = true;
    return done;
}

int nextFight(const std::vector<bool>& done)
{
    for (size_t i = 0; i < done.size(); i++)
        if (!done[i])
            return int(i);
    return int(done.size());
}

const LevelCap* capFrom(const GameData& d, int from)
{
    for (int i = std::max(0, from); i < int(d.fights.size()); i++)
        if (d.fights[i].cap >= 0)
            return &d.levelCaps[size_t(d.fights[i].cap)];
    return nullptr;
}

} // namespace nuzlocke
