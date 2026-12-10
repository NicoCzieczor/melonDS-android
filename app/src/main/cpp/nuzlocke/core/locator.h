// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Findet den laufenden Platin-Spielstand im Main-RAM und liest ihn mit.
//
// Grundlage (CLAUDE.md 8.3 und 14, am RAM-Dump geprüft): Der Spielstand liegt im RAM 1:1 wie in der .sav –
// General-Block (Trainer, Team, Pension …) und direkt dahinter der Storage-Block (Boxen). Es gibt mehrere Kopien
// (z. B. einen übrig gebliebenen Ladepuffer). Live ist die Kopie, deren Spielzeit weiterläuft.
//
// Suche (jedes Mal, kostet ≈ 1–2 ms für 4 MB): An jeder 4-Byte-Stelle „Kapazität 6, Anzahl 1–6“ (Team-Kopf im
// General-Block, +0x98/+0x9C) → dahinter so viele gültige Team-Pokémon (Prüfsumme, Kampfwerte glaubhaft) → Trainer-ID
// im Block passt zu einem davon → Spielzeit plausibel. Das ist ein Kandidat.
// Auswahl: die Kopie, deren Spielzeit sich zuletzt geändert hat; bei Gleichstand die höhere Spielzeit, dann die
// bisherige. So gewinnt nach dem Laden eines Savestates oder einem Reset immer die weiterlaufende Kopie.
// Ein neuer Stand gilt erst, wenn er zweimal hintereinander gleich gelesen wurde (das Spiel schreibt evtl. über
// mehrere Frames). Gelesen wird nur – nie in den RAM geschrieben.
//
// Kein Qt, kein melonDS, keine Threads: Session ruft update() im Hintergrund-Thread auf, Tests direkt mit Dumps.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "nuzlocke/core/save_block.h"

namespace nuzlocke {

constexpr uint32_t MAIN_RAM_BASE = 0x02000000;   // DS-Adresse von Offset 0 im Main-RAM

// Bestätigter Spielstand, roh. Unveränderlich – wird als shared_ptr<const> zwischen Threads weitergegeben.
// Entschlüsselt wird beim Empfänger (readSaveBlocks), mit dessen Spieldaten.
// Das Team im General-Block ist schon zusammengesetzt: je Pokémon der neueste Stand aus allen Kopien (im Kampf die
// Kampf-Kopie, siehe Locator), sauber verschlüsselt wie im Ruhezustand.
struct LiveSave
{
    uint32_t address = 0;            // DS-Adresse des General-Blocks
    std::vector<uint8_t> general;    // pt::GENERAL_SIZE Byte
    std::vector<uint8_t> storage;    // pt::STORAGE_SIZE Byte
    uint64_t frame = 0;              // Frame der RAM-Kopie
    std::array<bool, 6> partyFromBattle{};   // Werte dieses Team-Platzes stammen aus einer Kampf-Kopie
};

// Eine Team-Struktur im RAM: „Kapazität 6, Anzahl 1–6, dahinter die Pokémon (je 236 Byte)“. So liegt das Team im
// Spielstand, aber auch jede Kopie, die das Spiel für einen Kampf anlegt (eigene und gegnerische; an RAM-Dumps gesehen:
// je Seite eine Kopie vom Kampfbeginn und eine, die im Kampf mitläuft).
struct PartyCopy
{
    struct Mon
    {
        bool valid = false;                          // entschlüsselbar, Art 1–493, Kampfwerte glaubhaft
        uint64_t key = 0;                            // PID, TID, SID (monKey)
        std::array<uint8_t, PK4_PARTY_SIZE> dec{};   // entschlüsselt und sortiert
    };
    size_t offset = 0;               // Position der Kapazität im RAM
    int count = 0;
    std::array<Mon, 6> mons;         // gültig sind [0, count)
    bool allValid() const;
};

// Dauerhafter Schlüssel eines entschlüsselten Pokémon als Zahl (PID, TID, SID – wie Pokemon::key())
uint64_t monKey(const uint8_t* decrypted);

// Alle Team-Strukturen im RAM mit mindestens einem gültigen Pokémon unter den ersten beiden Plätzen
std::vector<PartyCopy> findParties(const uint8_t* ram, size_t size);

// Eine Kopie des Spielstands im RAM
struct SaveCandidate
{
    size_t offset = 0;               // Position des General-Blocks im RAM
    int partyCount = 0;
    PlayTime playTime;
};

enum class LiveState
{
    Searching,   // noch nie gefunden (kein Platin, Titelbild, noch kein Pokémon im Team …)
    Live,        // Spielstand gefunden und aktuell
    Lost,        // war gefunden, ist seit einer Weile weg (Reset, anderes Spiel …) – letzter Stand bleibt stehen
};

struct LocatorStatus
{
    LiveState state = LiveState::Searching;
    uint32_t address = 0;            // gewählte Kopie (DS-Adresse), 0 = keine
    int candidates = 0;              // Kopien beim letzten Lesen
    double scanMs = 0;               // Dauer des letzten Lesens (Suche + Auswahl + Vergleich)
    uint64_t reads = 0;
    long long playTime = -1;         // Spielzeit der gewählten Kopie beim letzten Lesen (Sekunden), -1 = keine
    // Spielzeit der gewählten Kopie lief schon weiter = echter Spielstand. Auf dem Titelbild gibt es nur Ladepuffer
    // (stehen still und werden vom Spiel teils überschrieben) → für den Run-Zustand nicht verwenden.
    bool ticking = false;
};

// Alle Kopien des Platin-Spielstands im RAM (siehe oben). ram[0] = DS-Adresse 0x02000000.
std::vector<SaveCandidate> findSaveBlocks(const uint8_t* ram, size_t size);
// Dasselbe aus schon gefundenen Team-Strukturen (spart die zweite Suche)
std::vector<SaveCandidate> saveBlocksFrom(const std::vector<PartyCopy>& parties, const uint8_t* ram, size_t size);

// Warum ist die Kopie an offset gerade kein gültiger Spielstand? (Diagnose, Text für das Log)
std::string explainSaveBlock(const uint8_t* ram, size_t size, size_t offset);

// Fingerabdrücke der Bereiche eines Spielstands (ohne Spielzeit und Footer) – „hat sich etwas geändert, und was?“
struct SaveRegions
{
    uint64_t trainer = 0, partyHead = 0, daycare = 0, storageRest = 0;
    uint64_t party[6] = {};
    uint64_t boxes[pt::BOX_COUNT] = {};
    uint64_t watched = 0;   // beobachtete Einzel-Bytes im General-Block (Story-Marker, Locator::watchGeneralBytes)
    bool operator==(const SaveRegions& o) const;
    uint64_t combined() const;
};
SaveRegions saveRegions(const uint8_t* general, const uint8_t* storage, const std::vector<size_t>& watch = {});
std::string describeChanges(const SaveRegions& before, const SaveRegions& after);   // z. B. „Team-Platz 2, Box 3“

class Locator
{
public:
    // Ein Lesevorgang auf einer RAM-Kopie. true = neuer bestätigter Stand, abholen mit save().
    bool update(const uint8_t* ram, size_t size, uint64_t frame);

    std::shared_ptr<const LiveSave> save() const { return published; }
    const LocatorStatus& status() const { return st; }

    // Zusätzlich auf diese Bytes im General-Block achten (Offsets): ändern sie sich, gibt es einen neuen Stand.
    // Für die Story-Marker (storyMarkerBytes) – Skript-Variablen/Flags gehören sonst nicht zum Fingerabdruck, weil
    // manche Variablen bei jedem Schritt zählen. Ohne das sähe die App einen Sieg erst bei der nächsten anderen Änderung.
    void watchGeneralBytes(std::vector<size_t> offsets) { watch = std::move(offsets); }

    // Stand für den Run-Zustand: nur der bestätigte Stand der gerade gewählten Kopie, und nur wenn deren Spielzeit
    // läuft. Nach einem Wechsel der Kopie steckt in save() bis „zweimal gleich“ noch der alte Stand – beim Start oft
    // der Ladepuffer vom Titelbild, und der kann ältere Boxen haben als das echte Spiel (das Spiel speichert den
    // Box-Block nur bei Änderungen, er kann in der anderen Hälfte der Datei neuer sein). Sonst nullptr.
    std::shared_ptr<const LiveSave> runSave() const;

    // Alle Team-Strukturen beim letzten Lesen (auch die der Kämpfe) – für BattleWatch, spart eine zweite Suche
    const std::vector<PartyCopy>& parties() const { return lastParties; }

    // Diagnose: Lesevorgänge in Folge ohne bestätigten Stand (erst ab dem ersten Fund) und Grund beim letzten.
    // Ab 8 in Folge (≈ 2 s) schreibt der Locator den Grund ins Log, danach alle ≈ 5 s eine Zusammenfassung.
    int unstableReads() const { return unstable; }
    const std::string& lastProblem() const { return problem; }

    // So viele Lesevorgänge ohne Kandidat, bis der Stand als verloren gilt (bei 4 pro Sekunde ≈ 2 s)
    static constexpr int LOST_AFTER = 8;

private:
    // Je Kopie: letzte Spielzeit, Lesevorgang der letzten Änderung (0 = nie gesehen) und des letzten Funds
    struct Track { PlayTime playTime; uint64_t changed = 0, seen = 0; };
    // Je (Team-Struktur, Pokémon): letzter Inhalt und wann er sich zuletzt geändert hat
    struct MonTrack { uint64_t hash = 0, changed = 0, seen = 0; std::array<uint8_t, PK4_PARTY_SIZE> dec{}; };

    // Team des gewählten Spielstands, je Pokémon der neueste Stand aus allen Kopien → in general eingesetzt
    void mergeParty(const std::vector<PartyCopy>& parties, size_t saveHeader, std::vector<uint8_t>& general,
                    std::array<bool, 6>& fromBattle, uint64_t tick);
    std::map<std::pair<size_t, uint64_t>, MonTrack> monTracks;

    void noteProblem(bool noCopy, const std::string& detail);
    void endProblem();
    std::string problemSummary() const;

    LocatorStatus st;
    std::map<size_t, Track> tracks;  // je Kopie (Offset) – wann lief ihre Spielzeit zuletzt weiter?
    size_t current = SIZE_MAX;       // gewählte Kopie
    SaveRegions last;                // Inhalt beim letzten gültigen Lesen (für „zweimal gleich“)
    std::vector<size_t> watch;       // watchGeneralBytes
    bool haveLast = false;
    uint64_t publishedSig = 0;
    int missed = 0;
    std::shared_ptr<const LiveSave> published;
    std::vector<PartyCopy> lastParties;

    int unstable = 0, noCopyReads = 0, changedReads = 0;
    std::map<std::string, int> reasons;   // Gründe in der laufenden Störung, mit Anzahl
    std::string problem;
};

} // namespace nuzlocke
