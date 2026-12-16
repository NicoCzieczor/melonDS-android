// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Läuft gerade ein Kampf – gegen wen, wo, welche Art (wild, Trainer, Doppel, Static …) – und wie ist er ausgegangen?
// Grundlage für „Erstbegegnung automatisch“ (CLAUDE.md 10.1, Phase 8). Die Suche im RAM macht das Spielmodul
// (GameModule::findBattles, Platin: game_platinum.cpp), hier steht nur, wann ein Kampf beginnt und endet.
//
// Gefunden 10.12.2026 (CLAUDE.md 8.3 „Kampf-Struktur“, pret field_battle_data_transfer.h, an Nicos Kampf-Dumps geprüft):
// Für jeden Kampf legt das Spiel eine FieldBattleDTO an: Kampfart, Zeiger auf die Teams (0 = Kopie des Spieler-Teams,
// 1 = Gegner), Ergebnis, Trainer-IDs, Karte. Die Teams haben den bekannten Aufbau (Kapazität 6, Anzahl, 6 × 236 Byte),
// der Locator findet sie ohnehin (findParties). Eine Kampf-Struktur erkennt man daran, dass Team-Zeiger 0 und 1 auf
// zwei dieser Team-Strukturen zeigen.
// Nach dem Kampf gibt das Spiel den Speicher frei, löscht ihn aber nicht – die Struktur bleibt eine Weile als Rest
// liegen (mit Ergebnis). „Kampf läuft“ heißt deshalb: Ergebnis noch 0 und das Gegner-Team liegt ein zweites Mal im RAM
// (die Kopie, mit der das Kampfsystem rechnet – sie verschwindet mit dem Kampf).
//
// Wilde Pokémon tragen schon im Kampf TID/SID des Spielers (pret CreateWildMon) → ihr Schlüssel ist der spätere
// Fang-Schlüssel. Kein Qt, kein melonDS, keine Threads, keine Spieldaten (roh, entschlüsselt beim Empfänger).
//
// Die Bits und Ergebnisse unten sind die von Platin und gelten als PokéHub-Werte für alle Spiele (andere Module
// übersetzen darauf).

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "nuzlocke/core/pk4.h"

namespace nuzlocke {

class GameModule;
struct PartyCopy;

namespace battle {
// FieldBattleDTO.battleType (pret include/constants/battle.h); 0 = wildes Pokémon, einzeln
constexpr uint32_t TRAINER = 1u << 0, DOUBLES = 1u << 1, LINK = 1u << 2, TWO_VS_TWO = 1u << 3, TAG = 1u << 4,
                   SAFARI = 1u << 5, AI = 1u << 6, FRONTIER = 1u << 7, ROAMER = 1u << 8, PAL_PARK = 1u << 9,
                   CATCH_TUTORIAL = 1u << 10;
// FieldBattleDTO.battleStatusMask
constexpr uint32_t STATUS_FIRST_BATTLE = 1u << 0, STATUS_HONEY_TREE = 1u << 1, STATUS_NO_RUNNING = 1u << 2,
                   STATUS_LEGENDARY = 1u << 3, STATUS_GIRATINA = 1u << 6;
// FieldBattleDTO.resultMask nach dem Kampf
enum Result { Unknown = 0, Win = 1, Lose = 2, Draw = 3, Captured = 4, PlayerFled = 5, EnemyFled = 6 };
const char* resultName(int r);   // "win", "lose", "draw", "captured", "fled", "enemyFled", "unknown"
} // namespace battle

// Ein Kampf (laufend oder gerade beendet). Unveränderlich, als shared_ptr<const> zwischen Threads.
struct LiveBattle
{
    uint32_t address = 0;            // DS-Adresse der Kampf-Struktur (Platin: FieldBattleDTO)
    uint32_t type = 0;               // battle::TRAINER …
    uint32_t status = 0;             // battle::STATUS_…
    int map = -1;                    // Karte (GameData::maps)
    int label = 0;                   // Ortsname (Nummer wie der Fangort)
    std::array<int, 4> trainers{};   // Trainer-IDs (Wildkampf: 0)
    // Gegner-Pokémon roh wie im RAM (Platin 236 Byte, S2/W2 220, ORAS 260 – lesen mit partyMonSize(Daten)), Team 1, bei
    // 2-gegen-2 danach Team 3
    std::vector<std::array<uint8_t, PK_MAX_PARTY_SIZE>> enemies;
    uint64_t firstKey = 0;           // Schlüssel des ersten Gegners (monKey) – erkennt denselben Kampf wieder
    bool ended = false;
    int result = battle::Unknown;    // nur wenn ended

    bool wild() const { return !(type & battle::TRAINER); }
    bool doubles() const { return (type & battle::DOUBLES) != 0; }
};

// Verfolgt Kämpfe über die Lesevorgänge. Session ruft update() nach jedem Locator::update im Hintergrund-Thread auf.
class BattleWatch
{
public:
    // game: Spielmodul des laufenden Spiels (Module sind statisch)
    explicit BattleWatch(const GameModule& game) : game(&game) {}

    // true = Kampf begonnen oder beendet (dann current()/ended() abholen)
    bool update(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties);

    // Laufender Kampf, sonst nullptr
    std::shared_ptr<const LiveBattle> current() const { return cur; }
    // Der Kampf, der in diesem Lesevorgang zu Ende ging (Ergebnis aus dem Rest der Struktur), sonst nullptr
    std::shared_ptr<const LiveBattle> ended() const { return justEnded; }

private:
    const GameModule* game;
    std::shared_ptr<const LiveBattle> cur, justEnded, pending;
    int missed = 0;                  // Lesevorgänge in Folge ohne den laufenden Kampf
    int activeResult = 0;            // letztes eindeutiges Ergebnis im laufenden Kampf (battle::Result; S2/W2)
    uint64_t lastSig = 0;            // Fingerabdruck der Team-Strukturen beim letzten Suchen
    bool haveSig = false;
    bool waiting = false;            // Struktur schon im RAM, aber Kampf-Engine noch nicht gestartet (ORAS Angeln)
};

// Eine Kampf-Struktur im RAM (laufend oder Rest, GameModule::findBattles). active = Kampf läuft.
struct BattleCandidate
{
    LiveBattle battle;
    bool active = false;
    // Darf einen neuen Kampf starten? false = Struktur nur vorbereitet (z. B. ORAS beim Angeln vor dem Kampf, noch
    // ohne BattleMons); ein bereits laufender Kampf bleibt bei active = true trotzdem aktiv (Abbau-Lücke am Kampfende).
    bool canStart = true;
    // Ergebnis (Bits 0–2 = battle::Result): Platin im Rest nach dem Kampf (Feld roh), S2/W2 schon im laufenden Kampf
    // (übersetzt, 0 = steht noch nicht fest)
    int rawResult = 0;
};

} // namespace nuzlocke
