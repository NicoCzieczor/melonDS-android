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
//
// Gen 5 (PK5, Schwarz/Weiß und S2/W2; S2/W2 Phase 3, nach PKHeX PK5.cs): gleiche Verschlüsselung und Sortierung,
// gleicher Kopf und Box-Teil (136 Byte), Team-Zusatz nur 84 Byte (Team 220 Byte, Kampfwerte an denselben Stellen).
// Anders im Box-Teil: Wesen eigenes Feld 0x41 (nicht PID % 25), 0x42 Bit 0 = versteckte Fähigkeit, Orte nur
// 0x7E/0x80 (keine Platin-Felder), Ball nur 0x83 (Nummern 17–25 = Turbo- … Traumball), 0x85 Bodenart statt
// Begegnungsart, Texte UTF-16 statt Gen-4-Zeichensatz. readPokemon wählt das Format nach GameData::generation.
//
// Gen 6 (PK6, X/Y und ORAS; ORAS Phase 3, nach PKHeX PK6.cs und Hub SaveViewer/oras-save.js): 232 Byte (Box) bzw. 260
// (Team = Box-Teil + 28 Byte Kampfwerte). Gleiche LCG-Verschlüsselung und Sortiertabelle, aber Blöcke à 56 Byte, Startwert
// und Sortierung aus der Verschlüsselungskonstante (EC, 0x00) statt Prüfsumme/PID; Kampfwerte ebenfalls mit EC. PID
// erst bei 0x18. Alle Felder an anderen Stellen (readPokemon6 in pk4.cpp), Texte UTF-16 mit ♂/♀ = 0xE08E/0xE08F.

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
constexpr size_t PK5_PARTY_SIZE = 220;   // Gen 5: Box-Teil + 84 Byte Kampfwerte (kleiner als Gen 4 – Puffer mit 236 passen)
constexpr size_t PK6_BOX_SIZE = 232;
constexpr size_t PK6_PARTY_SIZE = 260;
constexpr size_t PK_MAX_PARTY_SIZE = PK6_PARTY_SIZE;   // größter Team-Eintrag aller Formate (Puffergröße)

// Größe eines Team- bzw. Box-Eintrags im Format der Daten (GameData::generation): 236/220/260 bzw. 136/136/232
size_t partyMonSize(const GameData& data);
size_t boxMonSize(const GameData& data);

// Entschlüsselt und sortiert size Byte (136, 220 oder 236) von src nach out (gleiche Größe).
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

// Gen 6: dasselbe für PK6 (size 232 oder 260) – Startwert und Sortierung aus der EC, Blöcke à 56 Byte. Versteht wie
// decodePk4 Box-Teil und Kampfwerte je verschlüsselt oder offen.
Pk4Status decodePk6(const uint8_t* src, size_t size, uint8_t* out);
void encryptPk6(const uint8_t* decrypted, size_t size, uint8_t* out);
// Kampfwerte eines entschlüsselten PK6-Team-Eintrags glaubhaft? (wie partyStatsPlausible, Stellen 0xEC/0xF0/0xF2)
bool partyStatsPlausible6(const uint8_t* decrypted);

// Text im Gen-4-Zeichensatz (u16, Ende 0xFFFF oder 0) → UTF-8
std::string decodeGen4String(const GameData& data, const uint8_t* src, size_t maxBytes);
// Gen-5-Text (UTF-16, Ende 0xFFFF oder 0; 0x246D/0x246E = ♂/♀ wie PKHeX StringConverter5) → UTF-8
std::string decodeGen5String(const uint8_t* src, size_t maxBytes);
// Gen-6-Text (UTF-16, Ende 0; 0xE08E/0xE08F = ♂/♀ wie PKHeX StringConverter6) → UTF-8
std::string decodeGen6String(const uint8_t* src, size_t maxBytes);
// Text im Format der Daten (GameData::generation)
std::string decodePkString(const GameData& data, const uint8_t* src, size_t maxBytes);

struct Pk4Date
{
    int year = 0, month = 0, day = 0;   // year = 0: kein Datum
};

struct Pokemon
{
    uint32_t pid = 0;
    uint32_t ec = 0;             // Gen 6: Verschlüsselungskonstante (0x00); Gen 4/5: 0
    int species = 0;
    int form = 0;                // Form-Nummer im Spiel (GameData::formIndex macht daraus den Index in forms)
    int item = 0;
    int tid = 0, sid = 0;
    uint32_t exp = 0;
    int friendship = 0, ability = 0, language = 0;
    bool hiddenAbility = false;  // Gen 5: Fähigkeit ist die versteckte (Traumwelt); Gen 4 immer false
    std::array<int, 6> ev{}, iv{};
    std::vector<int> moves, pp, ppUps;   // nur belegte Attacken-Plätze
    bool egg = false, nicknamed = false, fateful = false;
    int gender = 0;              // 0 ♂, 1 ♀, 2 geschlechtslos
    std::string nickname;
    int version = 0;             // Herkunftsspiel
    std::string otName;
    int otGender = 0;
    Pk4Date eggDate, metDate;
    int eggLocation = 0, metLocation = 0;   // Gen 4: Platin-Feld, sonst DP-Feld (wie pt-save.js); Gen 5: 0x7E/0x80
    int metLevel = 0, pokerus = 0;
    int ball = 0;                // Item-Nummer des Balls (Gen 4 wie gespeichert; Gen 5/6: Ball 17–24 → 492–499, 25 → 576)
    int encounterType = 0;       // Gen 4: Begegnungsart (0x85); Gen 5/6: 0
    int nature = 0;              // Gen 4: PID % 25; Gen 5/6: eigenes Feld
    int level = 0;
    bool shiny = false;
    int growth = 0;              // Wachstum (Index in GameData::expTables) – nur zur Anzeige, nie zur Prüfung
    int expThis = 0, expNext = -1;          // EP für das aktuelle/nächste Level (-1 bei Level 100)
    int hiddenPowerType = 0, hiddenPowerPower = 0;

    bool inParty = false;        // aus einem Team-Eintrag (236, 220 bzw. 260 Byte) gelesen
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
    NoSpecies,      // Art 0 oder größer als die Daten kennen (Platin 493, S2/W2 649, ORAS 721)
    Implausible,    // nur mit checkParty: Kampfwerte nicht glaubhaft
};

// Liest ein Pokémon im Format der Daten (GameData::generation: 4 = PK4, 5 = PK5, 6 = PK6). size = boxMonSize(data)
// (Box) oder partyMonSize(data) (Team). Mit checkParty (nur Team) müssen auch die Kampfwerte glaubhaft sein –
// sonst hielte man beim Suchen im RAM ein Box-Pokémon mit beliebigen Bytes dahinter für ein Team-Pokémon.
std::optional<Pokemon> readPokemon(const GameData& data, const uint8_t* src, size_t size,
                                   Pk4Status* status = nullptr, bool checkParty = false);

// Level aus den EP (EP-Tabelle des Wachstums). Nur Anzeige – ein Randomizer kann das Wachstum geändert haben.
int levelFromExp(const GameData& data, int growth, uint32_t exp);

} // namespace nuzlocke
