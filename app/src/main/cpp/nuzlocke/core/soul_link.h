// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Soul Link: verknüpft die Pokémon zweier Spieler – Port von Hub SaveViewer/soul-link.js (compute, link, unlink,
// confirm, ignore, restore), gleiche Ergebnisse (geprüft mit tools/pokehub/check-soullink.mjs).
//
// Idee (wie Hub): Wer am selben Ort gefangen wurde, gehört zusammen.
//   - Begegnungsort = Ei-Ort (bei Eiern), sonst Fangort.
//   - An einem Ort auf jeder Seite genau ein Fang → Paar „sicher“. Mehrere → nach Fangdatum, dann Fanglevel sortiert
//     der Reihe nach verknüpft → „zu prüfen“.
//   - Getauschte Pokémon (anderer Originaltrainer) nie automatisch.
//   - Manuelle Korrekturen („Pins“) pro Pokémon-Schlüssel: Partner (beide Richtungen), bewusst ohne Partner, ignoriert.
//
// Anders als im Hub: keine „Festlegungen“ (fixes) – die App zeigt immer den echten Spielstand. Dazu Entry::autoLink
// (Shiny: Partner frei wählen, Nico 07.12.2026). Verschwundene Pokémon gibt der Aufrufer gar nicht erst herein
// (duo_state.h, „Verschwunden ≠ Verlust“).
// Kein Qt, kein melonDS, keine Threads.

#pragma once

#include <map>
#include <string>
#include <vector>

#include "nuzlocke/core/pk4.h"

namespace nuzlocke::soul {

enum class Status { Team, Box, Daycare, Dead, Fainted };
const char* statusName(Status s);   // "team", "box", "daycare", "dead", "fainted" (wie Hub)

struct Entry
{
    std::string key;            // Pokemon::key() bzw. Run-Kennung (Doppelgänger „…#2“)
    bool own = true;            // vom Spieler selbst gefangen (TID/SID passt)
    Status status = Status::Box;
    int order = 0;              // Reihenfolge auf der Seite (Team, Boxen, Pension …) – letzter Gleichstand-Brecher
    int met = 0, eggMet = 0, metLevel = 0;
    Pk4Date metDate, eggDate;
    bool autoLink = true;       // false: nie automatisch verknüpfen (Grund Shiny) – gibt es im Hub nicht
};

int encounterLocation(const Entry& e);   // Ei-Ort, sonst Fangort
int dateNum(const Entry& e);             // JJJJMMTT des Begegnungsdatums, ohne Datum 99999999

// Pin eines Pokémon (Hub: pins[key] = partnerKey | null | 'x')
struct Pin
{
    enum Kind { Partner, Blocked, Ignored } kind = Partner;
    std::string partner;        // nur bei Partner
    bool operator==(const Pin& o) const { return kind == o.kind && partner == o.partner; }
    bool operator!=(const Pin& o) const { return !(*this == o); }
};
using Pins = std::map<std::string, Pin>;

// Ergebnis – Pokémon als Index in A bzw. B
struct Pair
{
    int a = -1, b = -1;
    bool manual = false;        // Hub source: 'manual' | 'auto'
    bool sure = false;
    int loc = 0;
};

enum class Reason { Extra, NoMatch, Traded, NoLocation, Blocked, PartnerGone, Shiny };
const char* reasonName(Reason r);   // "extra", "noMatch", "traded", "noLocation", "blocked", "partnerGone", "shiny"

struct Unpaired
{
    int e = -1;
    Reason reason = Reason::NoMatch;
};

struct Warning
{
    enum Type { Death, Team, Solo } type = Death;
    int pair = -1;              // Death/Team: Index in Result::pairs
    bool sideA = false;         // Death: tot ist a · Team: im Team ist a · Solo: Pokémon auf Seite A
    int e = -1;                 // Solo: Index auf der Seite
};
const char* warningName(Warning::Type t);   // "death", "team", "solo"

struct Result
{
    std::vector<Pair> pairs;
    std::vector<Unpaired> unpairedA, unpairedB;
    std::vector<int> ignoredA, ignoredB;
    std::vector<Warning> warnings;
};

bool isDead(const Entry& e);   // Status tot oder K.O.

Result compute(const std::vector<Entry>& A, const std::vector<Entry>& B, const Pins& pins);

// Paar-Kennung: beide Schlüssel sortiert, mit „|“ verbunden (wie Hub pairId)
std::string pairId(const std::string& a, const std::string& b);

// ── Pins ändern (wie Hub, geben immer neue Pins zurück) ──
// Partner eines Pokémon laut Ergebnis, leer = keiner
std::string partnerOf(const Result& r, const std::vector<Entry>& A, const std::vector<Entry>& B, const std::string& key);
// a und b fest verknüpfen; bisherige Partner der beiden werden „ohne Partner“
Pins link(const Pins& pins, const Result& r, const std::vector<Entry>& A, const std::vector<Entry>& B,
          const std::string& a, const std::string& b);
Pins unlink(const Pins& pins, const std::string& a, const std::string& b);   // beide ohne Partner
Pins confirm(const Pins& pins, const std::string& a, const std::string& b);  // „zu prüfen“ → manuell
Pins ignore(const Pins& pins, const Result& r, const std::vector<Entry>& A, const std::vector<Entry>& B,
            const std::string& key);                                          // gehört nicht zum Run
Pins restore(const Pins& pins, const std::string& key);                       // zurück auf automatisch

} // namespace nuzlocke::soul
