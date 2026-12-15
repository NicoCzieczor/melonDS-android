// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Findet den laufenden Spielstand im Main-RAM und liest ihn mit. Was ein Spielstand ist und wie man ihn findet, weiß
// das Spielmodul (game_module.h, z. B. Platin: game_platinum.h) – hier steht nur, welche Kopie gilt.
//
// Grundlage (CLAUDE.md 8.3 und 14, am RAM-Dump geprüft): Es gibt mehrere Kopien des Spielstands im RAM (z. B. einen
// übrig gebliebenen Ladepuffer). Live ist die Kopie, deren Spielzeit weiterläuft.
//
// Suche (jedes Mal, kostet ≈ 1–2 ms für 4 MB): Das Modul findet alle Team-Strukturen und daraus die Kopien des
// Spielstands. Auswahl: die Kopie, deren Spielzeit sich zuletzt geändert hat; bei Gleichstand die höhere Spielzeit,
// dann die bisherige. So gewinnt nach dem Laden eines Savestates oder einem Reset immer die weiterlaufende Kopie.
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

class GameModule;

constexpr uint32_t MAIN_RAM_BASE = 0x02000000;   // DS-Adresse von Offset 0 im Main-RAM

// Bestätigter Spielstand, roh. Unveränderlich – wird als shared_ptr<const> zwischen Threads weitergegeben.
// Entschlüsselt wird beim Empfänger (readLive in game_module.h), mit dessen Spieldaten.
// Das Team im General-Block ist schon zusammengesetzt: je Pokémon der neueste Stand aus allen Kopien (im Kampf die
// Kampf-Kopie, siehe Locator), sauber verschlüsselt wie im Ruhezustand.
struct LiveSave
{
    const GameModule* game = nullptr;   // Modul, das ihn gefunden hat (weiß, was in general/storage steht)
    uint32_t address = 0;            // DS-Adresse des Spielstands (Platin: General-Block)
    std::vector<uint8_t> general;    // Platin: pt::GENERAL_SIZE Byte
    std::vector<uint8_t> storage;    // Platin: pt::STORAGE_SIZE Byte
    uint64_t frame = 0;              // Frame der RAM-Kopie
    std::array<bool, 6> partyFromBattle{};   // Werte dieses Team-Platzes stammen aus einer Kampf-Kopie
};

// Eine Team-Struktur im RAM: „Kapazität 6, Anzahl 1–6, dahinter die Pokémon (je 236 Byte, S2/W2 220)“. So liegt das Team im
// Spielstand, aber auch jede Kopie, die das Spiel für einen Kampf anlegt (eigene und gegnerische; an RAM-Dumps gesehen:
// je Seite eine Kopie vom Kampfbeginn und eine, die im Kampf mitläuft).
struct PartyCopy
{
    struct Mon
    {
        bool valid = false;                          // entschlüsselbar, Art bekannt (Platin 1–493), Kampfwerte glaubhaft
        uint64_t key = 0;                            // PID, TID, SID (monKey)
        std::array<uint8_t, PK_MAX_PARTY_SIZE> dec{};   // entschlüsselt und sortiert (größtes Format; GameModule::partyMonSize)
    };
    size_t offset = 0;               // Position der Kapazität im RAM
    int count = 0;
    std::array<Mon, 6> mons;         // gültig sind [0, count)
    bool allValid() const;
};

// Dauerhafter Schlüssel eines entschlüsselten Pokémon als Zahl (PID, TID, SID – wie Pokemon::key())
uint64_t monKey(const uint8_t* decrypted);
// Dasselbe für PK6 (PID bei 0x18 statt 0x00)
uint64_t monKey6(const uint8_t* decrypted);

// FNV-1a (64 Bit) über einen Bereich – Fingerabdruck für „hat sich etwas geändert?“
constexpr uint64_t FINGERPRINT_START = 0xCBF29CE484222325ull;
uint64_t fingerprint(const uint8_t* p, size_t n, uint64_t start = FINGERPRINT_START);

// Eine Kopie des Spielstands im RAM
struct SaveCandidate
{
    size_t offset = 0;               // Position des Spielstands im RAM (Platin: General-Block)
    int partyCount = 0;
    PlayTime playTime;               // laufende Spielzeit (Platin: im Spielstand; S2/W2: aus GameData)
    size_t aux = SIZE_MAX;           // Sache des Spielmoduls (S2/W2: Lage der GameData), SIZE_MAX = keine
    // Die Spielzeit dieser Kopie kann gerade laufen. Platin: immer (Ladepuffer erkennt man daran, dass sie steht).
    // S2/W2: nur mit GameData – nach einem Reset liegt der Spielstand wieder an derselben Stelle wie vorher, die
    // Spielzeit lief dort also schon einmal; auf dem Titelbild gilt er trotzdem nicht als laufend (kein Run).
    bool canTick = true;
};

// Live-Werte eines eigenen Pokémon im laufenden Kampf, die in keiner Team-Struktur stehen (S2/W2: BattleMons)
struct BattleMonStats
{
    uint64_t key = 0;                // monKey
    int hp = 0, maxHp = 0, level = 0;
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

// Fingerabdrücke der Bereiche eines Spielstands (ohne Spielzeit und Footer) – „hat sich etwas geändert, und was?“
// Welche Bereiche es gibt, legt das Spielmodul fest (GameModule::saveRegions), in fester Reihenfolge.
struct SaveRegions
{
    enum Kind : uint8_t { Trainer, PartyHead, Party, Daycare, Box, StorageRest, Watched };
    struct Part
    {
        Kind kind = Trainer;
        int index = 0;               // Team-Platz, Box (ab 0)
        uint64_t hash = 0;
        bool operator==(const Part& o) const { return kind == o.kind && index == o.index && hash == o.hash; }
    };
    std::vector<Part> parts;

    void add(Kind kind, int index, uint64_t hash) { parts.push_back({kind, index, hash}); }
    bool operator==(const SaveRegions& o) const { return parts == o.parts; }
    bool operator!=(const SaveRegions& o) const { return !(*this == o); }
    uint64_t combined() const;
};
std::string describeChanges(const SaveRegions& before, const SaveRegions& after);   // z. B. „Team-Platz 2, Box 3“

class Locator
{
public:
    // game: Spielmodul des laufenden Spiels (muss so lange leben wie der Locator – Module sind statisch)
    explicit Locator(const GameModule& game) : game(&game) {}

    // Ein Lesevorgang auf einer RAM-Kopie. true = neuer bestätigter Stand, abholen mit save().
    bool update(const uint8_t* ram, size_t size, uint64_t frame);

    std::shared_ptr<const LiveSave> save() const { return published; }
    const LocatorStatus& status() const { return st; }

    // Zusätzlich auf diese Bytes im Spielstand achten (Offsets in LiveSave::general): ändern sie sich, gibt es einen
    // neuen Stand. Für die Story-Marker (GameModule::watchedBytes) – Skript-Variablen/Flags gehören sonst nicht zum
    // Fingerabdruck, weil manche Variablen bei jedem Schritt zählen. Ohne das sähe die App einen Sieg erst bei der
    // nächsten anderen Änderung.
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
    struct MonTrack { uint64_t hash = 0, changed = 0, seen = 0; std::array<uint8_t, PK_MAX_PARTY_SIZE> dec{}; };
    // Letzter BattleMon-Wert für den kurzen Kampfende-Übergang (BattleMons weg, Live-Team noch nicht nachgezogen)
    struct HeldBattleMon { BattleMonStats stats; uint64_t saveHash = 0; };

    // Team des gewählten Spielstands, je Pokémon der neueste Stand aus allen Kopien → in general eingesetzt
    void mergeParty(const std::vector<PartyCopy>& parties, size_t saveHeader, std::vector<uint8_t>& general,
                    std::array<bool, 6>& fromBattle, uint64_t tick);
    // Ohne Kampf-Kopien (GameModule::mergesBattleParties false): Team des Spielstands, im Kampf mit den Live-Werten
    // aus GameModule::battleMonStats → in general eingesetzt
    void putPartyWithBattleStats(const std::vector<PartyCopy>& parties, const SaveCandidate& save, const uint8_t* ram,
                                 size_t size, std::vector<uint8_t>& general, std::array<bool, 6>& fromBattle);
    std::map<std::pair<size_t, uint64_t>, MonTrack> monTracks;
    std::map<uint64_t, HeldBattleMon> heldBattle;

    void noteProblem(bool noCopy, const std::string& detail);
    void endProblem();
    std::string problemSummary() const;

    const GameModule* game;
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
