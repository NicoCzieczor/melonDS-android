// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Ein Pokémon im Gen-4-Format (PK4) lesen – aus dem Spielstand oder direkt aus dem RAM (dort liegt es genauso).
// Port von Hub SaveViewer/pt-save.js (decryptPK4, readPK4, calcStats), dort nach PKHeX. Aufbau: CLAUDE.md 8.1.
//
//   136 Byte (Box) bzw. 236 Byte (Team = Box-Teil + 100 Byte Kampfwerte).
//   0x00 PID, 0x06 Prüfsumme; 0x08–0x87 vier Blöcke à 32 Byte, verschlüsselt (Startwert = Prüfsumme) und je nach PID
//   umsortiert. Team-Zusatz 0x88–0xEB verschlüsselt mit Startwert = PID.
//
// Die sechs Werte (EVs, DVs, Kampfwerte) stehen überall in Spiel-Reihenfolge: KP, Ang, Vert, Init, SpAng, SpVert.
// Achtung: GameData (BattleData::stats) hat KP, Ang, Vert, SpAng, SpVert, Init.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace nuzlocke {

class GameData;

constexpr size_t PK4_BOX_SIZE = 136;
constexpr size_t PK4_PARTY_SIZE = 236;

// Entschlüsselt und sortiert size Byte (136 oder 236) von src nach out (gleiche Größe).
// Rückgabe false = leerer Platz (die ersten 136 Byte sind alle 0), out bleibt dann unverändert.
// *checksumOk: Prüfsumme stimmt – nur dann ist es ein echtes Pokémon.
bool decryptPk4(const uint8_t* src, size_t size, uint8_t* out, bool* checksumOk);

// Kampfwerte eines entschlüsselten Team-Eintrags (236 Byte) glaubhaft? Level 1–100, alle sechs Werte 1–999,
// KP ≤ KP max. Bewusst ohne Basiswerte/Erfahrungskurven (Randomizer). Wie reader() in Hub LiveTest/live-mem.js.
bool partyStatsPlausible(const uint8_t* decrypted);

enum class Pk4Status;

// Wie decryptPk4, versteht aber auch Pokémon, an denen das Spiel gerade arbeitet: Es entschlüsselt Box-Teil und
// Kampfwerte nacheinander direkt im RAM, ein Lesen kann jeden Zwischenstand treffen (an RAM-Dumps gesehen: Box-Teil
// verschlüsselt + Kampfwerte offen und umgekehrt). Box-Teil: verschlüsselt, sonst offen – die Prüfsumme entscheidet.
// Kampfwerte (236 Byte): verschlüsselt, außer sie sind so unglaubhaft und offen glaubhaft.
// Ergebnis Ok, Empty oder BadChecksum; out = entschlüsselt und sortiert (bei BadChecksum: Versuch „verschlüsselt“).
// Die Flags @0x04 (Spiel arbeitet gerade daran) stehen in out immer auf 0 – gleicher Inhalt ergibt gleiche Bytes.
Pk4Status decodePk4(const uint8_t* src, size_t size, uint8_t* out);

// Gegenstück: entschlüsseltes, sortiertes Pokémon → Prüfsumme setzen, Blöcke zurücksortieren, verschlüsseln.
// Ergibt genau die Bytes, die das Spiel im Ruhezustand ablegt (Flags @0x04 = 0). Wie encryptPK4 in pt-save.js.
void encryptPk4(const uint8_t* decrypted, size_t size, uint8_t* out);

// Text im Gen-4-Zeichensatz (u16, Ende 0xFFFF oder 0) → UTF-8
std::string decodeGen4String(const GameData& data, const uint8_t* src, size_t maxBytes);

struct Pk4Date
{
    int year = 0, month = 0, day = 0;   // year = 0: kein Datum
};

struct Pokemon
{
    uint32_t pid = 0;
    int species = 0;
    int form = 0;                // Form-Nummer im Spiel (GameData::formIndex macht daraus den Index in forms)
    int item = 0;
    int tid = 0, sid = 0;
    uint32_t exp = 0;
    int friendship = 0, ability = 0, language = 0;
    std::array<int, 6> ev{}, iv{};
    std::vector<int> moves, pp, ppUps;   // nur belegte Attacken-Plätze
    bool egg = false, nicknamed = false, fateful = false;
    int gender = 0;              // 0 ♂, 1 ♀, 2 geschlechtslos
    std::string nickname;
    int version = 0;             // Herkunftsspiel
    std::string otName;
    int otGender = 0;
    Pk4Date eggDate, metDate;
    int eggLocation = 0, metLocation = 0;   // Platin-Feld, sonst DP-Feld (wie pt-save.js)
    int metLevel = 0, pokerus = 0, ball = 0, encounterType = 0;
    int nature = 0;              // PID % 25
    int level = 0;
    bool shiny = false;
    int growth = 0;              // Wachstum (Index in GameData::expTables) – nur zur Anzeige, nie zur Prüfung
    int expThis = 0, expNext = -1;          // EP für das aktuelle/nächste Level (-1 bei Level 100)
    int hiddenPowerType = 0, hiddenPowerPower = 0;

    bool inParty = false;        // aus einem Team-Eintrag (236 Byte) gelesen
    uint32_t status = 0;         // nur Team
    int hp = 0;                  // Team: aktuelle KP; Box: KP max (wie pt-save.js)
    std::array<int, 6> stats{};  // Team: aus den Kampfwerten; Box: berechnet

    // Dauerhafter Schlüssel, bleibt bei Entwicklung/Umzug/Spitzname gleich. Format wie Hub SoulLink.monKey:
    // PID hex (klein, ohne führende Nullen) - TID - SID dezimal, z. B. "4fbba15c-13706-52857"
    std::string key() const;
    // Begegnungsort für Nuzlocke/Soul Link: Ei-Ort, falls vorhanden, sonst Fangort (wie soul-link.js)
    int encounterLocation() const { return eggLocation ? eggLocation : metLocation; }
};

enum class Pk4Status
{
    Ok,
    Empty,          // Platz leer (alles 0)
    BadChecksum,    // Prüfsumme falsch – kaputt oder gar kein Pokémon
    NoSpecies,      // Art 0 oder > 493
    Implausible,    // nur mit checkParty: Kampfwerte nicht glaubhaft
};

// Liest ein Pokémon. size = 136 (Box) oder 236 (Team). Mit checkParty (nur bei 236) müssen auch die Kampfwerte
// glaubhaft sein – sonst hielte man beim Suchen im RAM ein Box-Pokémon mit beliebigen Bytes dahinter für ein Team-Pokémon.
std::optional<Pokemon> readPokemon(const GameData& data, const uint8_t* src, size_t size,
                                   Pk4Status* status = nullptr, bool checkParty = false);

// Level aus den EP (EP-Tabelle des Wachstums). Nur Anzeige – ein Randomizer kann das Wachstum geändert haben.
int levelFromExp(const GameData& data, int growth, uint32_t exp);

} // namespace nuzlocke
