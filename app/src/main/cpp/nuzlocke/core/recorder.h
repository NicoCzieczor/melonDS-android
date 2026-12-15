// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Mitschnitt für die Forschung (Entwickler → „Mitschnitt (Kämpfe, Story)“, S2/W2 Begegnungen Phase 1): schreibt bei
// jedem Lesevorgang ins Log, was sich an der Kampf-Struktur geändert hat (GameModule::battleTrace), legt an den
// spannenden Stellen automatisch RAM-Dumps an und meldet, welche Skript-Flags/-Variablen sich ändern
// (GameModule::storyLayout) – Grundlage für Kampfausgang, Begegnungsarten und Story-Marker. Nico spielt einfach, ich
// werte Log und Dumps aus.
//
// Läuft nur im Worker der Session (kein eigener Thread, keine Sperren). Kein Qt, kein melonDS.

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "nuzlocke/core/game_module.h"

namespace nuzlocke {

class Recorder
{
public:
    // Ein Lesevorgang. save = gewählter Live-Stand (für „Gegner im Spielstand?“ und die Lage der Flags), darf nullptr
    // sein. dumpDir leer = keine Dumps.
    void update(const GameModule& game, const GameData* data, const uint8_t* ram, size_t size,
                const std::vector<PartyCopy>& parties, const LiveSave* save, uint64_t frame, const std::string& dumpDir);
    // Spielwechsel oder Mitschnitt aus: alles vergessen (die Dump-Grenze bleibt)
    void reset();

private:
    void dump(const uint8_t* ram, size_t size, uint64_t frame, const std::string& dir, const std::string& what);
    void traceStory(const GameModule& game, const uint8_t* ram, size_t size, const LiveSave* save);

    BattleTrace last;
    int battleNo = 0;                    // Kämpfe seit dem Start (für die Dump-Namen)
    int dumpsLeft = 40;                  // je Programmstart (4 MB je Dump)
    bool resultDumped = false;
    // Nach dem Kampf: Gegner, die noch im Spielstand auftauchen könnten (gefangen), und wie lange noch geschaut wird
    std::vector<uint64_t> follow;
    int followReads = 0;
    uint64_t goneFrame = 0;
    // Skript-Speicher beim letzten Lesen (Variablen, dann Flags) und Lage im RAM
    std::vector<uint8_t> story;
    size_t storyAt = 0;
    std::map<int, int> changes;          // Nummer (Variable 0x4000…, Flag als −1 − Nr.) → Änderungen bisher
};

} // namespace nuzlocke
