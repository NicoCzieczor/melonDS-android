// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Duo (Phase 7): der gemeinsame Stand zweier Spieler in der Supabase-Tabelle duo_sessions.state (CLAUDE.md 10).
// Eigenes Format (Nico, 07.12.2026) – nicht das der Website (Duo/shared-state.js); die Website würde unsere Felder
// beim Speichern wegwerfen, deshalb erkennt sharedFromJson Website-Sessions und lehnt sie ab.
//
//   { app: "pokehub-emu", v: 1, lastWriter, sides: { "1": Seite, "2": Seite }, pins: { Schlüssel: Partner | null | "x" },
//     locks: [Paar-Kennung] }
//
// Jede App schreibt nur ihre eigene Seite (und Pins/Locks, wenn ihr Spieler etwas verknüpft). Eine Seite entsteht aus
// dem Live-Spielstand und dem Run (Schicksal: tot bleibt tot). Was von außen kommt, wird geprüft (sideFromJson).
// KP im Kampf laufen nicht über diesen Stand, sondern als Broadcast (duo_client, Schritt 7b).
// Kein Qt, kein melonDS, keine Threads.

#pragma once

#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "nuzlocke/core/encounters.h"
#include "nuzlocke/core/pk4.h"
#include "nuzlocke/core/soul_link.h"
#include "nuzlocke/third_party/nlohmann/json.hpp"

namespace nuzlocke {

struct RunState;
struct SaveContents;

namespace duo {

inline constexpr const char* APP = "pokehub-emu";
inline constexpr int VERSION = 1;
inline constexpr size_t MAX_MONS = 1200;   // Platin 548, S2/W2 728, ORAS 6 + 31 × 30 + 2 = 938, dazu Tote/Freigelassene

struct Mon
{
    std::string key;                // Run-Kennung: Pokemon::key(), Doppelgänger „…#2“ (wie tracker.h MonSnap::id)
    int species = 0, form = 0;      // form = Form-Nummer im Spiel
    std::string nick;               // nur mit Spitzname
    int level = 0, gender = 0;      // gender 0 ♂, 1 ♀, 2 –
    bool shiny = false, egg = false, own = true;
    std::string area = "box";       // "team" | "box" | "daycare" | "none" (nicht im Spielstand: tot, freigelassen, PC-Cursor)
    int box = -1, slot = 0;
    int met = 0, metLevel = 0, eggMet = 0, ball = 0;
    Pk4Date metDate, eggDate;
    std::string fate = "alive";     // "alive" | "dead" | "gone" (aus dem Run)
    int deathLevel = 0;
    std::string linkDeath;          // tot durch Soul Link: Schlüssel des Partners, der gestorben ist (RunMon::linkPartner)
    long long deathMs = 0;          // wann gestorben (Uhr des Besitzers, RunMon::deathMs) – kennzeichnet genau diesen Tod
    int hp = 0, maxHp = 0;
    int status = 0;                 // Status-Bits (nur Team)
    // Optional (ab ORAS Phase 7, nur Team, ältere Apps lassen sie weg): Wesen, Fähigkeit, Item, Attacken + AP
    int nature = -1;                // 0–24 (-1 = unbekannt)
    int ability = 0;
    int item = 0;
    std::vector<int> moves;         // bis zu 4 Attacken-IDs
    std::vector<int> pp;            // aktuelle AP je Attacke
    std::vector<int> ppUps;         // AP-Plus (0–3) je Attacke
};

struct Side
{
    std::string name;
    int tid = 0, sid = 0;
    std::string game = "platinum";
    long long playTime = 0;         // Sekunden
    std::array<bool, 8> badges{};
    bool champion = false;
    std::vector<Mon> mons;          // Team, Boxen, Pension (wie im Spielstand), danach nur noch aus dem Run Bekannte
    // Sperren dieser Seite (Phase 8, encounters.h evaluateEncounters → groups): je Sperre Vertreter, Grund und alle
    // gesperrten Arten. Im Soul Link gelten sie für beide (CLAUDE.md 10.1). Fehlt bei älteren Apps → leer. Setzt
    // duo::Host, nicht buildSide (braucht Spieldaten).
    std::vector<BlockGroup> blocked;
};

// Eigene Seite aus dem Live-Spielstand; run = Run desselben Trainers (sonst ignoriert) oder nullptr
Side buildSide(const SaveContents& live, const RunState* run);

nlohmann::json sideToJson(const Side& s);
// Geprüft wie Hub cleanSharedState: kaputte Pokémon fallen weg, Texte mit Steuerzeichen oder zu lang werden leer.
// nullopt = keine Seite (kein Objekt, kein Trainer)
std::optional<Side> sideFromJson(const nlohmann::json& j);

// Soul-Link-Einträge einer Seite (Entry::order = Index in Side::mons). Verschwundene fehlen („Verschwunden ≠
// Verlust“: kein Link, Partner bleibt frei), Shinys werden nie automatisch verknüpft, tot = Run-Schicksal.
std::vector<soul::Entry> linkEntries(const Side& s);

struct Shared
{
    std::string lastWriter;         // Kennung des Geräts, das zuletzt geschrieben hat (eigenes Echo erkennen)
    std::array<std::optional<Side>, 2> sides;   // [0] = Platz 1, [1] = Platz 2
    soul::Pins pins;
    // Shiny-Links (soul::pairId): ein Shiny frei mit einem Pokémon der anderen Seite verknüpft – fest, nie wieder lösen.
    // Zusätzlich zu den normalen Paaren (Nico, 08.12.2026): Das Ziel behält seinen Partner und hat dann zwei.
    std::set<std::string> locks;
    // „Tod zurücknehmen“ im Duo für ein Pokémon der anderen Seite (Nico, 08.12.2026): Schlüssel → Mon::deathMs des
    // Todes, der zurückgenommen werden soll. Die App des Besitzers nimmt ihn zurück (soulLinkFates). Bleibt stehen –
    // stirbt es später wieder, passt die Zeit nicht mehr.
    std::map<std::string, long long> revives;
};

// Paarbildung über beide Seiten (A = Platz 1). Pins auf verschwundene Pokémon zählen nicht – der Partner wird
// wieder frei und darf automatisch verknüpft werden („Verschwunden ≠ Verlust“). Fehlt eine Seite, ist sie leer.
// Shiny-Links (locks) gelten, solange beide da sind, auf verschiedenen Seiten stehen und einer Shiny ist; jedes
// Pokémon hat höchstens einen (widersprechen sich zwei, gilt der erste). Sie kommen zu den normalen Paaren dazu:
// Ein Shiny hat nur seinen Shiny-Link (Partner-Pins von und auf Shinys zählen nicht), das Ziel behält seinen
// normalen Partner. Beispiel: Groudon ═ Bisaflor (normal) und Turtok✦ ═ Bisaflor (Shiny-Link).
struct Links
{
    std::vector<soul::Entry> A, B;
    soul::Pins pins;                // die tatsächlich benutzten Pins
    soul::Result result;            // normale Paare (soul::compute)
    std::vector<std::pair<int, int>> shiny;      // Shiny-Links, die gerade gelten: Index in A, Index in B
    std::map<std::string, std::string> shinyOf;  // Schlüssel → Partner über den Shiny-Link (beide Richtungen)
};
// Spielen beide dasselbe Spiel (Side::game, S2 und W2 zählen als eins)? Fehlt eine Seite: true. Sonst gibt es keine
// Paare (computeLinks leer) – Soul Link geht nur im selben Spiel.
bool sameGame(const Shared& s);
Links computeLinks(const Shared& s);

// Alle Verknüpfungen (normale Paare + Shiny-Links) als Index-Paare in A/B
std::vector<std::pair<int, int>> allLinks(const Links& l);
// Soul-Link-Gruppe von key: alle Pokémon, die über Verknüpfungen zusammenhängen (key selbst zuerst; ohne Partner nur
// key, unbekannt leer). Tod als Kette (Nico, 08.12.2026): stirbt eins, stirbt die ganze Gruppe.
std::vector<std::string> linkGroup(const Links& l, const std::string& key);

// Tod im Paar (Nico, 08.12.2026: „Tod = Tod“): Ein Pokémon zählt als tot, wenn es tot ist – außer es ist nur durch
// Soul Link gestorben (linkDeath = sein Partner) und dieser Partner lebt wieder (dann lebt es gleich wieder mit).
bool deadInPair(const Mon& m, const Mon& partner);

// Soul-Link-Tod: Was die App im eigenen Run (Platz mySlot) eintragen soll. kill = eigenes lebt, ein verknüpfter Partner
// (Paar oder Shiny-Link) ist tot (nicht durch das eigene gestorben, nicht von Hand verschont – RunMon::linkSpared); je
// Pokémon höchstens einmal. Über die Apps beider Spieler läuft das als Kette weiter (Turtok✦ → Bisaflor → Groudon).
// revive = eigenes ist durch Soul Link tot (RunMon::linkPartner) und dieser Partner lebt wieder. Leer, wenn eine Seite
// fehlt oder der Run nicht zum Trainer der eigenen Seite gehört.
// reviveAsked = der Partner hat den Tod im Duo zurückgenommen (Shared::revives passt zu RunMon::deathMs).
struct LinkFates
{
    std::vector<std::pair<std::string, std::string>> kill;   // (eigener Schlüssel, Schlüssel des toten Partners)
    std::vector<std::string> revive;
    std::vector<std::string> reviveAsked;
};
LinkFates soulLinkFates(const Shared& s, int mySlot, const RunState& run);

// Tod im Duo (Knöpfe der Paar-Schublade, 08.12.2026). act:
//   "kill" a     – eigenes Pokémon a als tot markieren (der Partner stirbt im Soul Link automatisch mit)
//   "revive" a b – Tod zurücknehmen für a und b und alle Toten ihrer Soul-Link-Gruppe (beide Seiten möglich): eigene
//                  sofort im Run, die des Partners per Auftrag (Shared::revives) – seine App nimmt sie zurück
// nullopt = nichts zu tun (unbekannt, Ei, schon lebendig/tot, Partner-Tod ohne Zeit).
struct FateEdit
{
    std::vector<std::string> killOwn, reviveOwn;
    std::map<std::string, long long> revives;   // dazu für Shared::revives
};
std::optional<FateEdit> fateAction(const Shared& s, int mySlot, const std::string& act, const std::string& a,
                                   const std::string& b = {});

// Paar ändern (Oberfläche; beide Spieler dürfen alle Paare ändern, wie Hub). act:
//   "confirm" a b – „zu prüfen“ bestätigen (a und b müssen gerade ein Paar sein)
//   "link" a b    – a und b verknüpfen (Partner wählen); bisherige Partner werden „ohne Partner“. Ist einer der beiden
//                   Shiny, entsteht stattdessen ein Shiny-Link (locks): fest (Nico, 07.12.2026), und niemand verliert
//                   dabei seinen Partner (08.12.2026). Geht nur, wenn keiner der beiden schon einen Shiny-Link hat.
//   "unlink" a b  – normales Paar trennen, beide ohne Partner
//   "none" a      – a ohne Partner (trennt ein bestehendes normales Paar)
//   "ignore" a    – a gehört nicht zum Run (nicht mit Shiny-Link)
//   "restore" a   – a zurück auf automatisch; gesperrte („ohne Partner“) Pokémon am gleichen Ort auf der anderen
//                   Seite werden mit freigegeben – sonst bliebe a nach „Trennen“ allein (Nico, 08.12.2026)
// nullopt = nicht erlaubt: unbekannter Schlüssel (auch Verschwundene), Shiny mit Shiny-Link (alles fest), b nicht auf
// der anderen Seite. Das Ziel eines Shiny-Links darf seinen normalen Partner weiter ändern.
struct LinkEdit
{
    soul::Pins pins;
    std::set<std::string> locks;
};
std::optional<LinkEdit> linkAction(const Shared& s, const std::string& act, const std::string& a, const std::string& b = {});

nlohmann::json sharedToJson(const Shared& s);
// nullopt: kein Stand dieser App – Website-Session (team1, box1 …) oder kein Objekt. {} = leerer Stand.
std::optional<Shared> sharedFromJson(const nlohmann::json& j);

// Zusammenführen bei Konflikt (wie Hub mergeSharedState): base = letzter gemeinsamer Stand (nullptr = unbekannt →
// bei Pins gilt die Datenbank), local = eigener, server = aus der Datenbank. Eigene Seite (mySlot 1/2) immer von hier,
// die andere von der Datenbank; Pins je Schlüssel: hier geändert → eigener, sonst Datenbank; Locks: Vereinigung.
Shared merge(const Shared* base, const Shared& local, const Shared& server, int mySlot);

// Pins ↔ JSON (null = ohne Partner, "x" = ignoriert)
nlohmann::json pinsToJson(const soul::Pins& p);
soul::Pins pinsFromJson(const nlohmann::json& j);

bool validKey(const std::string& key);   // „<hex>-<tid>-<sid>[#n]“

} // namespace duo
} // namespace nuzlocke
