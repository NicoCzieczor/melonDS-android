// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Alles, was je Spiel anders ist, hinter einer Schnittstelle (CLAUDE.md 15 „Mehrere Spiele“, S2/W2 Phase 1):
// Wie sieht ein Team im RAM aus, wo liegt der Spielstand und wie liest man ihn, woran erkennt man einen Kampf, welche
// Datendatei gehört dazu. Session, Locator, BattleWatch und die Oberflächen kennen nur diese Schnittstelle – ein neues
// Spiel braucht ein neues Modul und seine Daten, sonst nichts.
//
// GameModule ist eine abstrakte Klasse (wie ein Interface in Java): „= 0“ heißt, jedes Spiel muss die Funktion selbst
// liefern. Je Spiel gibt es genau ein Modul-Objekt – statisch, lebt die ganze Laufzeit, ändert sich nie. Zeiger darauf
// dürfen deshalb ohne Sperre zwischen Threads weitergegeben werden. Bisher: Platin (game_platinum.h), Schwarz 2 /
// Weiß 2 (game_b2w2.h), Omega Rubin / Alpha Saphir (game_oras.h, 3DS: Spielcode = Title-ID in 16 Hex-Ziffern).
//
// Kein Qt, kein melonDS.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "nuzlocke/core/battle.h"
#include "nuzlocke/core/locator.h"
#include "nuzlocke/core/save_block.h"

namespace nuzlocke {

class GameData;

// Fehlersuche (Entwickler → Mitschnitt, recorder.h): die Kampf-Struktur roh, wie sie gerade im RAM steht – auch
// Felder, die PokéHub (noch) nicht auswertet
struct BattleTrace
{
    bool present = false;         // eine laufende Kampf-Struktur ist da
    std::string text;             // eine Zeile fürs Log; ändert sich, sobald sich im RAM etwas ändert ("" = nichts da)
    int result = -1;              // Ergebnis-Feld roh, -1 = keins
    std::vector<uint64_t> foes;   // Schlüssel der Gegner (monKey)
};
// Skript-Variablen und -Flags im Spielstand, relativ zu seinem Anfang im RAM (LiveSave::address); varCount 0 = unbekannt
struct StoryLayout
{
    size_t vars = 0;
    int varFirst = 0, varCount = 0;   // Variable Nr. varFirst liegt bei vars (je u16)
    size_t flags = 0;
    int flagCount = 0;                // Flag n = Bit n % 8 von Byte flags + n / 8
};

class GameModule
{
public:
    virtual ~GameModule() = default;

    // --- Kennung ---
    // Schlüssel des Spiels: steht in Run-Dateien, im Duo und in GameData::game („platinum“)
    virtual std::string key() const = 0;
    // Originaldaten (Pokédex, Attacken …), erzeugt von tools/pokehub/gen-data-*.mjs: „pt-original.json“
    virtual std::string dataFile() const = 0;
    // Gehört der Spielcode der ROM („CPUD“) zu diesem Modul?
    virtual bool handles(const std::string& gameCode) const = 0;

    // --- Spielstand im RAM (für den Locator; ram[0] = ramBase()) ---
    // Adresse von ram[0] im Spiel – nur für Adressen in Log und Diagnose. DS: Main-RAM 0x02000000; 3DS: Heap 0x08000000
    virtual uint32_t ramBase() const { return MAIN_RAM_BASE; }
    // Alle Team-Strukturen im RAM – die des Spielstands und die Kopien, die das Spiel für Kämpfe anlegt
    virtual std::vector<PartyCopy> findParties(const uint8_t* ram, size_t size) const = 0;
    // Kopien des Spielstands, gefunden über ihre Team-Struktur
    virtual std::vector<SaveCandidate> saveBlocksFrom(const std::vector<PartyCopy>& parties, const uint8_t* ram,
                                                      size_t size) const = 0;
    // Warum ist die Kopie an offset gerade kein gültiger Spielstand? (Diagnose, Text für das Log)
    virtual std::string explainSaveBlock(const uint8_t* ram, size_t size, size_t offset) const = 0;
    // Spielstand (aus saveBlocksFrom) herauskopieren – so, wie ihn das Spiel beim Speichern ablegen würde (S2/W2:
    // mit laufender Spielzeit und Zone, die nur in GameData live sind). false = passt nicht mehr in den RAM.
    virtual bool cutSave(const uint8_t* ram, size_t size, const SaveCandidate& save, std::vector<uint8_t>& general,
                         std::vector<uint8_t>& storage) const = 0;
    // Lage der Team-Struktur relativ zum Spielstand (offset + partyOffset() = PartyCopy::offset)
    virtual size_t partyOffset() const = 0;
    // Lage der Team-Struktur, die zum Spielstand save gehört (PartyCopy::offset). Normal save.offset + partyOffset();
    // ORAS: das Live-Team liegt nicht im Spielstand, sondern in einem eigenen Objekt (GameData → PokeParty).
    virtual size_t livePartyOffset(const uint8_t* ram, size_t size, const SaveCandidate& save) const
    {
        (void)ram, (void)size;
        return save.offset + partyOffset();
    }
    // Größe eines Team-Eintrags (Platin 236, S2/W2 220, ORAS 260 Byte) – höchstens PK_MAX_PARTY_SIZE (PartyCopy::Mon::dec)
    virtual size_t partyMonSize() const = 0;
    // Team-Pokémon (entschlüsselt) sauber verschlüsselt an Platz slot der herauskopierten Kopie einsetzen
    virtual void putPartyMon(const uint8_t* decrypted, int slot, std::vector<uint8_t>& general) const = 0;
    // Im Kampf: Team aus den Kampf-Kopien einmischen (Locator::mergeParty)? Platin: ja – eine Kampf-Kopie des Teams
    // läuft live mit. S2/W2: nein – deren KP laufen nicht live, dafür battleMonStats.
    virtual bool mergesBattleParties() const = 0;
    // Live-Werte der eigenen Pokémon im laufenden Kampf, die in keiner Team-Struktur stehen (S2/W2: BattleMons).
    // Nur gefragt, wenn mergesBattleParties() false ist. Leer = kein Kampf.
    virtual std::vector<BattleMonStats> battleMonStats(const uint8_t* ram, size_t size,
                                                       const std::vector<PartyCopy>& parties,
                                                       const SaveCandidate& save) const = 0;
    // Fingerabdrücke der Bereiche („hat sich etwas geändert, und was?“) – ohne Spielzeit, sonst gäbe es jede Sekunde
    // einen neuen Stand. watch = zusätzliche Einzel-Bytes in general (watchedBytes).
    virtual SaveRegions saveRegions(const uint8_t* general, const uint8_t* storage,
                                    const std::vector<size_t>& watch) const = 0;
    // Bytes in general, auf die der Locator zusätzlich achtet (Story-Marker, Karte)
    virtual std::vector<size_t> watchedBytes(const GameData& d) const = 0;

    // --- Spielstand lesen ---
    virtual SaveContents readSave(const GameData& d, const uint8_t* general, const uint8_t* storage) const = 0;

    // --- Kämpfe (für BattleWatch) ---
    // Alle Kampf-Strukturen im RAM (laufende und Reste). Kampfart in den PokéHub-Bits battle::TRAINER … (= Platin-Werte;
    // andere Spiele übersetzen ihre eigenen Werte darauf).
    virtual std::vector<BattleCandidate> findBattles(const uint8_t* ram, size_t size,
                                                     const std::vector<PartyCopy>& parties) const = 0;
    // Weiß das Modul, wie ein Kampf ausging (gefangen, geflohen …)? Nur dann zeichnet der Run Begegnungen auf
    // (Erstbegegnung, gesperrte Familien). Platin und S2/W2: ja.
    virtual bool knowsBattleResult() const = 0;

    // --- Run ---
    // Fangort des Starters (mit Fanglevel 5, ohne Ei-Ort): Platin 16 (Route 201), S2/W2 117 (Eventura City)
    virtual int starterMetLocation() const = 0;

    // --- Fehlersuche (Mitschnitt) – Spiele ohne eigene Fassung liefern nichts ---
    // d nur für lesbare Namen (darf nullptr sein)
    virtual BattleTrace battleTrace(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties,
                                    const GameData* d) const
    {
        (void)ram, (void)size, (void)parties, (void)d;
        return {};
    }
    virtual StoryLayout storyLayout() const { return {}; }
};

// Modul zum Spielcode der ROM („CPUD“, 3DS: Title-ID „000400000011C400“); nullptr = Spiel wird (noch) nicht unterstützt
const GameModule* moduleForCode(const std::string& gameCode);
// Modul zum Schlüssel („platinum“); nullptr = unbekannt
const GameModule* moduleByKey(const std::string& key);
// Alle Module
const std::vector<const GameModule*>& allModules();

// Live-Spielstand lesen – mit dem Modul, das ihn gefunden hat. Ohne Modul: leer.
SaveContents readLive(const GameData& d, const LiveSave& save);

} // namespace nuzlocke
