// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Seiten-Daten der PokéHub-Seiten als JSON – einmal in C++ für beide Oberflächen:
//  - Desktop (Qt/QML): PokeHubBridge wandelt das JSON in QVariant um (desktop/PokeHubJson).
//  - Android (Compose): json.dump() → JNI → Kotlin.
// Texte sind deutsch und fertig zum Anzeigen (Zahlen wie „1,5 m“ schon formatiert). Bild-Adressen (Sprites, Symbole,
// Orden) baut die Oberfläche selbst aus den Namen/Nummern.
//
// „Leere“ Ergebnisse sind {} bzw. [] (nie null) – die Seiten greifen direkt auf Felder zu.
// Kein Qt, kein melonDS, keine Threads; alle Funktionen sind reine Funktionen ihrer Eingaben.

#pragma once

#include <array>
#include <string>
#include <vector>

#include "nuzlocke/third_party/nlohmann/json.hpp"

namespace nuzlocke {

class GameData;
struct LiveSave;
struct Pokemon;
struct RunState;
struct SaveContents;
namespace duo { struct Shared; struct LiveTeam; }

namespace views {

using json = nlohmann::json;

// ── Live-Spielstand (Team-Seite) ────────────────────────────────────────────────────────────────────────────────

// Ein Pokémon für Kacheln und Detail-Popup: { key, nick, species, name, form, formName, sprite, female, egg, level,
// hp, maxHp, fainted, gender, status, shiny, fromBattle, types, item, nature, ability, moves: [{ name, type, pp,
// maxPp }], exp, expThis, expNext, metLocation, eggLocation, metLevel, metDate, ball, ballKey, ot, tid, friendship }
json mon(const GameData& d, const Pokemon& m, bool fromBattle);

// { state, inBattle, trainer: { name, tid, badges, playTime }, party, daycare (+ levelNow), boxed, currentBox,
//   boxNames }. state kommt von der Oberfläche: "none" | "other" | "search" | "live" | "lost".
// contents = entschlüsselter Stand (nullptr → nur state); save liefert, welche Team-Plätze aus dem Kampf stammen.
json live(const GameData& d, const std::string& state, const LiveSave* save, const SaveContents* contents);

// Eine Box: 30 Einträge, Pokémon oder null (leerer Platz). Ungültige Box → []
json box(const GameData& d, const SaveContents* contents, int box);

// ── Run ─────────────────────────────────────────────────────────────────────────────────────────────────────────

// Orden jetzt: aus dem Live-Stand, sonst aus dem Run
std::array<bool, 8> badgesNow(const SaveContents* live, const RunState* run);
// Story-Kämpfe geschafft: aus dem Live-Stand (Marker), sonst nur über die Orden aus dem Run
std::vector<bool> fightsDoneNow(const GameData& d, const SaveContents* live, const RunState* run);

// Protokoll für „Verlauf“ (älteste zuerst): [{ type, name, sub, species, time, chapter, badge }]
json runLog(const GameData& d, const RunState* run);
// Für die Team-Seite: { dead: { Schlüssel: { level, time } }, cap: { level, name, final, over: [{ nick, level }] } }
json runSummary(const GameData& d, const RunState* run, const SaveContents* live);
// Run-Seite: { hasRun, next, doneCount, capLevel, fights: [{ cls, kind, name, place, ace, cap, badge, done }],
//   badges: [{ bit, earned }], caught, dead, gone, graves: [{ species, name, level, place, time }],
//   goneList: [{ species, name, level }] }
json runPage(const GameData& d, const RunState* run, const SaveContents* live);

// ── Duo (Phase 7) ───────────────────────────────────────────────────────────────────────────────────────────────

// Duo-Seite: { status (= duo::Client::status()), mySlot, me: Seite | null, partner: Seite | null }
// Seite = { slot, name, tid, badges, champion, playTime, live, battle, team: [Pokémon], boxed, dead, gone }
// Pokémon wie mon() (Felder für Kacheln und Steckbrief): key, nick, species, name, form, formName, sprite, female,
// egg, level, hp, maxHp, fainted, gender, status, shiny, fromBattle, types, metLocation, eggLocation, metLevel,
// metDate, ball, ballKey, own, dead, deathLevel. mySlot 0 (keine Session) → me/partner null.
// partnerLive = KP/Status des Partners aus dem Broadcast (nur übergeben, solange er online ist): ersetzt die
// gespeicherten Werte, live = true; battle = Partner kämpft. fromBattle ist hier immer false (der gespeicherte Stand
// zieht alle ≤ 30 s nach – ein Vergleich damit würde flackern).
json duoPage(const GameData& d, const json& status, const duo::Shared& shared, int mySlot, const duo::LiveTeam* partnerLive);

// Soul-Link-Paare (7d), Abschnitte wie Hub SaveViewer linkRows – das eigene Pokémon steht immer unter „me“:
// { todo: Anzahl zu klären, pairs: Anzahl Paare,
//   sections: [{ key: death|teamDiff|teamSolo|team|box|grave|solo, title, hint, todo, rows: [Zeile] }] (nur nicht leere),
//   ignored: [Chip + { mine }] }
// Zeile = { id, type: pair|solo, state: ok|death|team|dead|solo, loc, src: auto|check|manual|locked|"", srcText,
//           me: Chip | null, partner: Chip | null, note, markDead: Schlüssel des eigenen Pokémon, das laut Soul Link
//           mitsterben muss | "" }
// Chip = { key, nick, species, form, sprite, female, egg, level, shiny, dead, where }
// null ohne Session oder solange eine Seite fehlt.
json duoLinks(const GameData& d, const duo::Shared& shared, int mySlot);

// „Partner wählen“ für das Pokémon key (eigenes oder das des Partners), Kandidaten von der anderen Seite wie Hub
// openPicker: { self: Chip + { mine }, loc, current: Chip | null,
//   groups: [{ title, items: [Chip + { sub, lock }] }] } – lock = das Paar wird fest (einer ist Shiny).
// {} = geht nicht (unbekannt, verschwunden, festes Paar, keine Session).
json duoPick(const GameData& d, const duo::Shared& shared, int mySlot, const std::string& key);

// ── Nachschlagen (Typen, Pokédex, Fangrate, Schaden) ────────────────────────────────────────────────────────────

// [{ id, key, de, en }] – nur echte Typen (ohne „???“)
json types(const GameData& d);
// { x4: [Typ-Nr.], x2, x1, x05, x025, x0 }
json defenseProfile(const GameData& d, int def1, int def2);
json offenseProfile(const GameData& d, int atk);
// [{ id, name }] – Pokémon mit genau dieser Typ-Kombination (t2 = -1: nur ein Typ)
json speciesWithTypes(const GameData& d, int t1, int t2);
// [{ id, name, types }] – Suche nach Name oder Nummer, leer = alle
json searchSpecies(const GameData& d, const std::string& query);
// Alles für die Pokémon-Seite; form = -1 Grundform, sonst Index in den Formen. Unbekannt → {}
json speciesDetail(const GameData& d, int id, int form);

// input = { species, form, level, hp, falseSwipe, status: "none|sleep|other", firstTurn, dark, diving, caught, turn }
// → { catchRate, maxHp, balls: [{ key, name, probability, throws, note, multiplier }] }; unbekannte Art → {}
json catchChances(const GameData& d, const json& input);

// Auswahllisten des Schadensrechners: [{ value, text }] (Fähigkeiten zusätzlich pinch)
json natureOptions(const GameData& d);
json abilityOptions(const GameData& d, int species, int form);
json itemOptions(int species, bool attacker);
// Schadens-Attacken: leere Suche = was das Pokémon lernen kann, sonst alle passenden. [{ id, name, type, cat, power,
// varPower, learn }], lernbare zuerst, dann nach Stärke
json moveOptions(const GameData& d, int species, int form, const std::string& query);
// Eine Schadens-Attacke { id, name, type, cat, power, varPower } – {}, wenn es keine ist
json damageMove(const GameData& d, int id);
// input = { atk: Seite, def: Seite, move, power, burn, screens, weather: "none|sun|rain", pinch, hp }
// Seite = { species, form, level, nature, iv: [6], ev: [6], stageAtk, stageSpA, stageDef, stageSpD, stageSpe, ability,
// item, par } → fertige Anzeige-Texte und Zahlen ({ ok: false, message } bei Fehler)
json damage(const GameData& d, const json& input);

// Verteiler für alle Nachschlage-Ansichten (Android: eine JNI-Funktion; nuzlocke_check view):
// name = Funktionsname oben (types, effectiveness, defenseProfile, offenseProfile, speciesWithTypes, searchSpecies,
// speciesDetail, catchChances, natureOptions, abilityOptions, itemOptions, moveOptions, damageMove, damage),
// args = Objekt mit den Parametern unter ihren Namen oben (catchChances/damage: args = input).
// Unbekannter Name → { error }
json call(const GameData& d, const std::string& name, const json& args);

// ── Bausteine (auch für Tests) ──────────────────────────────────────────────────────────────────────────────────

// Deutsche Zahl wie QLocale(German): Tausenderpunkte, Komma, kaufmännisch gerundet („1.234,5“)
std::string formatDe(double value, int decimals);
std::string formatDe(long long value);
// Spielzeit „12:05“ (Stunden ohne Begrenzung)
std::string playTimeText(long long seconds);

} // namespace views
} // namespace nuzlocke
