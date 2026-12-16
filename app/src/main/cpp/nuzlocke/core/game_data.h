// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Spieldaten eines Spiels: Typen, Attacken, Fähigkeiten, Pokémon mit Formen, Learnsets, Entwicklungen …
// Kommen aus einer JSON-Datei (Original: src/nuzlocke/data/pt-original.json bzw. b2w2-original.json, erzeugt von
// tools/pokehub/gen-data-*.mjs; Platin zusätzlich aus der geladenen ROM). Kein Qt, kein melonDS → auch auf Android.
//
// Nummern sind die Spiel-Nummern: species[392] = Panferno, moves[53] = Flammenwurf. Eintrag 0 ist jeweils leer.
// Typ-Nummern: 0 Normal … 16 Unlicht; Platin zusätzlich 17 = „???“ (nur Fluch). Werte-Reihenfolge: KP, Ang, Vert,
// SpAng, SpVert, Init.

#pragma once

#include <array>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace nuzlocke {

struct TypeInfo
{
    std::string key;   // "fire"
    std::string de;    // "Feuer"
    std::string en;    // "Fire"
};

enum class MoveCategory { Status, Physical, Special };

struct MoveInfo
{
    int id = 0;
    std::string key;         // wie PokeAPI/Hub: "dragon-rage"
    std::string de, en;
    int type = 0;
    MoveCategory category = MoveCategory::Status;
    int power = 0;           // 0 bei Status-Attacken und bei variabler Stärke (siehe varPower)
    bool varPower = false;   // Stärke hängt von etwas ab (Rückkehr, Fußkick, Kraftreserve …)
    int accuracy = 0;        // 0 = trifft immer
    int pp = 0;
    int priority = 0;
    std::string effect;      // Effekt-Name aus pret, z. B. "BURN_HIT"
    int effectChance = 0;    // Prozent
    bool contact = false;
    std::string descDe, descEn;
};

struct AbilityInfo
{
    int id = 0;
    std::string key;         // wie PokeAPI/Hub: "huge-power"
    std::string de, en, descDe, descEn;
};

struct Learnset
{
    std::vector<std::pair<int, int>> level;   // (Level, Attacke)
    std::vector<int> tm;                      // Index in GameData::machines (0 = TM01 … 92 = VM01)
    std::vector<int> tutor;                   // Attacken
    std::vector<int> egg;                     // Attacken
};

struct Evolution
{
    int to = 0;              // Ziel-Pokémon
    std::string method;      // "level", "use_item", "trade", "level_happiness_day", "level_moss_rock" …
    int level = 0, item = 0, move = 0, species = 0, beauty = 0;
};

// Werte, die sich je Form unterscheiden können
struct BattleData
{
    std::vector<int> types;              // 1 oder 2 Typen
    std::array<int, 6> stats{};
    std::vector<int> abilities;          // 1 oder 2
    int hiddenAbility = 0;               // versteckte Fähigkeit (ab Gen 5), 0 = keine
    int catchRate = 0;
    int baseExp = 0;
    std::array<int, 6> evYield{};
    int gender = 0;                      // 0 nur ♂ … 254 nur ♀, 255 geschlechtslos; sonst Anteil ♀ ≈ Wert/256
    int growth = 0;                      // Index in GameData::growthRates
    std::vector<int> eggGroups;
    int hatchCycles = 0;
    int friendship = 0;
    std::vector<int> heldItems;          // Gen 5: Platz 0/1/2 = 50 %/5 %/1 % (0 = keins); Platin: nur die vorhandenen
    int heightDm = 0;                    // Dezimeter
    int weightHg = 0;                    // Hektogramm
    Learnset learnset;
};

// Formen stehen in Spiel-Reihenfolge: forms[i].game == i + 1 (Grundform = 0, nicht in der Liste)
struct FormInfo : BattleData
{
    int game = 0;                        // Form-Nummer im Spiel (Feld im Pokémon-Datensatz), z. B. Rotom 1 = Hitze
    std::string key;                     // "origin", "heat", "b" …
    std::string de, en;                  // "Urform", "Hitze-Rotom", "B"
    std::string sprite;                  // Sprite-Name bei PokeAPI: "10007" (Giratina-Urform), "201-b" (Icognito B)
    bool look = false;                   // keine eigenen Werte (Werte der Grundform; ggf. andere Typen) – Formeo, Arceus, Icognito …
    bool battleOnly = false;             // gibt es nur im Kampf (Formeo-Wetter, Kinoso-Sonne)
};

// Wo ein Pokémon wild vorkommt (aus der Hub-Karte)
struct WildEncounter
{
    int location = 0;        // Index in GameData::locations
    std::string area;        // Teilbereich, z. B. „1F“ (oft leer)
    int table = -1;          // Begegnungstabelle im Spiel (ein Ort kann mehrere haben, z. B. Route 204 Süd/Nord)
    // Platin: morning, day, night, surf, oldRod, goodRod, superRod, swarm, radar, dualSlot
    // Gen 5: grass, darkGrass, shakingGrass, surf, surfRipple, superRod, superRodRipple
    std::string method;
    int percent = -1;        // -1 = keine Angabe (Schwarm, Pokéradar, GBA-Slot)
    int minLevel = 0, maxLevel = 0;
    std::string season;      // Gen 5: "" = ganzjährig, sonst spring, summer, autumn, winter
};

struct LocationInfo
{
    std::string de, en;
    std::string type;        // route, city, town, place
    std::vector<int> locs;   // Fangort-Nummern des Orts (Gen-5-Daten; Platin: leer)
};

struct SpeciesInfo : BattleData
{
    int id = 0;
    std::string de, en;
    std::string categoryDe, categoryEn;  // „Flamme“ (Flamme-Pokémon)
    std::string formDe, formEn;          // Name der Grundform, falls es Formen gibt („Wandelform“)
    bool femaleSprite = false;           // Weibchen sieht anders aus (eigenes Sprite, z. B. Hippopotas)
    std::vector<Evolution> evolutions;
    std::vector<FormInfo> forms;         // nur Formen mit eigenen Werten (Deoxys, Burmadame, Giratina, Shaymin, Rotom)
    std::vector<WildEncounter> wild;     // leer = nicht wild anzutreffen
};

struct NamePair
{
    std::string key, de, en;
};

struct Machine
{
    std::string name;   // "TM06", "VM01"
    int move = 0;
};

// Level-Cap eines Pflichtkampfs (Hub Duo/level-caps.js, deutsche Namen aus dem Run-Dashboard), in Spielreihenfolge
struct LevelCap
{
    int cap = 0;
    std::string de, en;      // „Veit“ / „Roark“
    std::string type;        // Typ-Schlüssel der Arena („rock“), leer bei Top Vier
    bool final = false;      // Top Vier / Champion
};

// Woran der Spielstand einen Story-Kampf als gewonnen erkennt (CLAUDE.md 8.4; Auswertung: save_block readFightsDone).
// Story-Kämpfe setzen das Trainer-Flag „besiegt“ nicht, sondern eigene Marker, die das Spiel nur nach dem Sieg erreicht.
struct StoryMarker
{
    enum Kind { None, Party, Badge, Var, Flag } kind = None;
    int id = 0;    // Badge: Orden-Bit · Var: Nummer (0x4000 …) · Flag: Nummer
    int min = 1;   // Var: geschafft ab diesem Wert
};

// Story-Kampf für die Run-Seite (Hub Bosse/bosses.json „story“, aus pret/pokeplatinum), in Spielreihenfolge.
// Deutsche Klassen/Namen aus Hub Karte/trainer-classes.js. Erzeugt von tools/pokehub/gen-data-pt.mjs.
struct Fight
{
    std::string key;              // „LEADER_ROARK“, „RIVAL_ROUTE_201“
    std::string cls;              // Trainerklasse (Bild im Hub): „LEADER_ROARK“, „RIVAL“, „GALACTIC_BOSS“ …
    NamePair kind, name, place;   // „Arenaleiter“ · „Veit“ · „Erzelingen“
    bool rival = false;           // im Spiel heißt er wie der Rivale im Spielstand (name ist nur der Platzhalter „Barry“)
    std::vector<int> ids;         // Trainer-IDs (Rivale: je Starter eine) – für das Flag „besiegt“
    int ace = 0;                  // höchstes Level im Gegner-Team (Originaldaten)
    int cap = -1;                 // Index in levelCaps, -1 = kein Cap-Kampf
    int badge = -1;               // Arena: Orden-Bit (0 Kohle … 7 Leucht, wie TrainerInfo::badges), sonst -1
    StoryMarker done;             // woran „gewonnen“ erkannt wird
    std::string sprite;           // Trainer-Bild: GameData::trainerSprites + sprite + „.png“ (leer = keins)
    std::string altSprite;        // alternatives Trainer-Bild (ORAS: Brix statt Maike bei Spielerin)
    NamePair altKind;             // alternative Klasse (ORAS: „Rivale“ für Brix statt „Rivalin“ für Maike)
    bool partnerRival = false;    // Mehrfachkampf, der Rivale kämpft an der Seite des Spielers
    std::string partner;          // fester Partner im Mehrfachkampf (z. B. „Troy“ auf Insel im Süden)
};

// Karte (Map-Header) im Spiel; die aktuelle steht im Spielstand (save_block readPlayerLocation, CLAUDE.md 8.3)
struct MapInfo
{
    std::string key;          // pret-Name klein: „route_201“, „jubilife_city_mart“
    int loc = 0;              // Ortsname = Nummer im Fangort-Feld (metLocation), das Spiel schreibt beim Fangen genau diesen
    enum Type { None, Outdoors, Town, Indoors, Cave, Underground } type = None;
    bool wild = false;        // Karte hat wilde Pokémon (Originaldaten)
};

// Ort für die Erstbegegnung (Phase 8): Routen und Gebiete in Spielreihenfolge (Hub locations.js + Städte mit wilden
// Pokémon), je Ort die Fangort-Nummern, die dazu gehören (Siegesstraße hat zwei)
struct RouteInfo
{
    std::string name;         // „Route 201“, „Kraterberg“
    std::vector<int> locs;    // Fangort-Nummern (metLocation, MapInfo::loc)
};

// Ort ohne wilde Pokémon (Stadt …): liegt in der Spielreihenfolge hinter routes[after] (−1 = vor dem ersten)
struct PlaceAnchor
{
    std::string name;
    std::vector<int> locs;
    int after = -1;
};

class GameData
{
public:
    // Liest die JSON-Daten. Bei Fehler: nullptr und Beschreibung in *error.
    // variant: Edition, wenn eine Datei für zwei gilt (S2/W2: "black2" / "white2", Schlüssel aus games.h) – dann
    // bleiben nur die wilden Pokémon dieser Edition, und gameName ist ihr Name. Leer = alles behalten.
    static std::unique_ptr<GameData> fromJson(const std::string& json, std::string* error,
                                              const std::string& variant = std::string());

    std::string game;       // Spiel, für das die Daten gelten: "platinum", "b2w2" (beide Editionen)
    std::string gameName;   // „Platin“, „Weiß 2“
    std::string variant;    // geladene Edition ("white2"), leer = keine Auswahl
    int generation = 4;
    // Ordner der Pokémon-Sprites bei PokeAPI (endet auf „/“; Weibchen in „female/“ darunter)
    std::string spriteBase;
    // Text für Entwicklungen an einem Ort („level_moss_rock“ → „Lv.-Up am Moosfelsen (Ewigenwald)“); fehlt einer,
    // gilt der Platin-Text
    std::map<std::string, std::string> evoPlaces;

    std::vector<TypeInfo> types;
    std::vector<std::vector<double>> typeChart;   // typeChart[Angriff][Verteidigung] = 0, 0.5, 1 oder 2
    std::vector<NamePair> eggGroups;
    std::vector<NamePair> growthRates;
    std::vector<std::vector<int>> expTables;      // expTables[Wachstum][Level 0–100]
    std::vector<NamePair> natures;                // 25 Wesen in Spiel-Reihenfolge (Nr. = PID % 25)
    std::vector<Machine> machines;
    std::vector<NamePair> items;
    std::vector<AbilityInfo> abilities;
    std::vector<MoveInfo> moves;
    std::vector<LocationInfo> locations;
    std::vector<SpeciesInfo> species;

    // Gen-4-Zeichentabelle: chars[Code] = Zeichen als UTF-8, "" = keins (Spitznamen, OT-Namen)
    std::vector<std::string> chars;
    // Fang-/Ei-Orte im Pokémon-Datensatz: (erste Nummer, Namen), absteigend sortiert (3000, 2000, 0)
    std::vector<std::pair<int, std::vector<NamePair>>> metLocationTables;
    // Level-Caps; der nächste Kampf ist Eintrag Nr. „Anzahl Orden“ (ab 8 Orden: Top Vier)
    std::vector<LevelCap> levelCaps;
    // Story-Kämpfe in Spielreihenfolge (Run-Seite)
    std::vector<Fight> fights;
    // Bilder der Run-Seite (online): Ordner der Trainer-Bilder, Orden-Bild je Bit (leer = keins)
    std::string trainerSprites;
    std::array<std::string, 8> badgeImages;
    // Karten, Index = Map-Header-Nummer (pret generated/map_headers.txt)
    std::vector<MapInfo> maps;
    // Orte für die Erstbegegnung in Spielreihenfolge
    std::vector<RouteInfo> routes;
    // Orte ohne wilde Pokémon mit ihrer Lage zwischen den routes
    std::vector<PlaceAnchor> placeAnchors;

    int speciesCount() const { return species.empty() ? 0 : int(species.size()) - 1; }
    int moveCount() const { return moves.empty() ? 0 : int(moves.size()) - 1; }

    // Index in species[s].forms zur Form-Nummer aus dem Spiel; -1 = Grundform (auch bei unbekannter Nummer)
    int formIndex(int species, int gameForm) const;
    // Werte einer Art in einer Form (formIndex wie oben, -1 = Grundform); nullptr bei unbekannter Art
    const BattleData* battleData(int species, int formIndex) const;
    // Name eines Fang-/Ei-Orts (wie Hub HubSave.locName); nullptr = unbekannt oder 0
    const NamePair* metLocation(int id) const;
    // Karte zur Nummer; nullptr = unbekannt (−1, außerhalb)
    const MapInfo* map(int id) const { return id >= 0 && id < int(maps.size()) ? &maps[size_t(id)] : nullptr; }
    // Ortsname einer Karte (wie beim Fangort); nullptr = unbekannt
    const NamePair* mapLocation(int id) const { const MapInfo* m = map(id); return m ? metLocation(m->loc) : nullptr; }
    // Ort (Index in routes) zu einer Fangort-Nummer; -1 = keiner
    int routeOfLoc(int loc) const;
    // Stadt o. ä. zu einer Fangort-Nummer; nullptr = keine
    const PlaceAnchor* anchorOfLoc(int loc) const;
    // Adresse des Trainer-Bilds eines Kampfs bzw. des Orden-Bilds zu einem Bit; "" = keins
    std::string trainerImage(const Fight& f, bool alt = false) const
    {
        const std::string& sp = (alt && !f.altSprite.empty()) ? f.altSprite : f.sprite;
        return sp.empty() || trainerSprites.empty() ? std::string() : trainerSprites + sp + ".png";
    }
    std::string badgeImage(int bit) const { return bit >= 0 && bit < 8 ? badgeImages[size_t(bit)] : std::string(); }
};

// Fortschritt in den Story-Kämpfen. Mit Spielstand: SaveContents::fightsDone (je Kampf über seinen Marker).
// Ohne Spielstand (nur Orden aus dem Run bekannt): alles bis zur letzten geschafften Arena gilt als geschafft,
// mit Champ-Titel alles.
std::vector<bool> fightsDoneByBadges(const GameData& d, const std::array<bool, 8>& badges, bool champion);
// Index des nächsten Kampfs = erster nicht geschaffter (done.size() = alle geschafft)
int nextFight(const std::vector<bool>& done);
// Level-Cap des ersten Cap-Kampfs ab Kampf Nr. from; nullptr = keiner mehr (Champ geschafft)
const LevelCap* capFrom(const GameData& d, int from);

} // namespace nuzlocke
