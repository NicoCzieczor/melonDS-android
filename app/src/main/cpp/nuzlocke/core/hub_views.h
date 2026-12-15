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
#include <map>
#include <string>
#include <vector>

#include "nuzlocke/third_party/nlohmann/json.hpp"

namespace nuzlocke {

class GameData;
struct LiveBattle;
struct LiveSave;
struct Pokemon;
struct RunState;
struct SaveContents;
struct BlockGroup;
namespace duo { struct Shared; struct LiveTeam; }

namespace views {

using json = nlohmann::json;

// ── Live-Spielstand (Team-Seite) ────────────────────────────────────────────────────────────────────────────────

// Ein Pokémon für Kacheln und Detail-Popup: { key, nick, species, name, form, formName, sprite, female, egg, level,
// hp, maxHp, fainted, gender, status, shiny, fromBattle, types, item, nature, ability, moves: [{ name, type, pp,
// maxPp }], exp, expThis, expNext, metLocation, eggLocation, metLevel, metDate, ball, ballKey, ot, tid, friendship }
json mon(const GameData& d, const Pokemon& m, bool fromBattle);

// { state, inBattle, trainer: { name, tid, badges, playTime }, location (Ortsname der aktuellen Karte, "" = unbekannt),
//   party, daycare (+ levelNow), boxed, currentBox, boxNames }. state kommt von der Oberfläche: "none" | "other" | "search" | "live" | "lost".
// contents = entschlüsselter Stand (nullptr → nur state); save liefert, welche Team-Plätze aus dem Kampf stammen.
json live(const GameData& d, const std::string& state, const LiveSave* save, const SaveContents* contents);

// Eine Box: 30 Einträge, Pokémon oder null (leerer Platz). Ungültige Box → []
json box(const GameData& d, const SaveContents* contents, int box);

// ── Run ─────────────────────────────────────────────────────────────────────────────────────────────────────────

// Orden jetzt: aus dem Live-Stand, sonst aus dem Run
std::array<bool, 8> badgesNow(const SaveContents* live, const RunState* run);
// Story-Kämpfe geschafft: aus dem Live-Stand (Marker), sonst nur über die Orden aus dem Run
std::vector<bool> fightsDoneNow(const GameData& d, const SaveContents* live, const RunState* run);

// Protokoll für „Verlauf“ (älteste zuerst): [{ type, name, sub, detail (Erklärung, z. B. falsch entwickelt; fehlt
// meist), species, time, chapter, badge, badgeImage (Orden-Bild) }]. Dazu (Phase 8)
// verpasste Erstbegegnungen als type „missed“ an ihrer Stelle in der Zeit; gefangene haben „Erstbegegnung“ im sub.
json runLog(const GameData& d, const RunState* run);
// Für die Team-Seite: { dead: { Schlüssel: { level, time, soulLink, place (Sterbeort, "" = unbekannt), wrongEvo (falsch entwickelt: Grund der Sperre, "" = nein), wrongEvoText (dasselbe als Satz) } }, cap: { level, name, final, over: [{ nick, level }] } }
json runSummary(const GameData& d, const RunState* run, const SaveContents* live);
// Run-Seite: { hasRun, next, doneCount, capLevel, fights: [{ cls, kind, name, place, ace, cap, badge, done, sprite
//   (Trainer-Bild), badgeImage, partner (Mehrfachkampf: Name des Rivalen an der Seite des Spielers; fehlt sonst) }],
//   badges: [{ bit, earned, image }], caught, dead, gone, graves: [{ species, name, level, place (Begegnung), time,
//   diedAt (Sterbeort, "" = unbekannt) }],
//   goneList: [{ species, name, level }] }
json runPage(const GameData& d, const RunState* run, const SaveContents* live);

// ── Begegnungen (Phase 8, Regeln CLAUDE.md 10.1, Auswertung encounters.h) ──────────────────────────────────────

// Seite „Begegnungen“: { hasRun, here (Ort des Spielers, Index in rows, -1), counts: { caught, missed, open },
//   starter: Chip | null, rows: [Ort], near: [Index in rows] (kurze Liste, Nico 10.12.: der Ort davor, der Ort, an
//   dem man steht, und die nächsten 2 – der Rest zum Ausklappen), hereMarker: { after (Index in rows, −1 = vor dem
//   ersten), name } | null (man steht in einer Stadt ohne wilde Pokémon: Markierung hinter rows[after]),
//   blocked: [{ species (Vertreter), name, sprite, why, kind: missed|dead|wheel|dupe, partner, covers: [Namen der
//   übrigen gesperrten Arten] }] – je Sperre eine Kachel (Nico 10.12.), sortiert: verpasst, tot, Glücksrad, Dupe;
//   partner = nur beim Soul-Link-Partner gesperrt, why „bei Kai: …“), blockedCounts: { missed, dead, wheel, dupe }
//   (Anzahl Sperren), blockedSpecies (Anzahl gesperrter Arten),
//   battle: { kind: counts|done|blocked|double|exempt|shiny|noRoute, text, route } | null (nur Wildkampf) }
// Ort = { name, state: open|caught|missed, here, result (Text: „gefangen“, „geflohen“, „besiegt“ …, "" vor der App),
//   before (vor der App gefangen – nur aus dem Fangort), time, mon: Chip | null, skipped: [{ species, sprite, why }],
//   later (Begegnungen danach) }
// Chip = { key, species, form, sprite, nick, level, shiny, fate: alive|dead|gone|"" ("" = wildes Pokémon) }
// partnerBlocked/partnerName: gesperrte Arten des Soul-Link-Partners (duo::Host::partnerBlocks) – gelten für beide
// (10.1), zählen fürs Urteil über den laufenden Kampf mit, nicht rückwirkend für schon entschiedene Orte.
json routes(const GameData& d, const RunState* run, const SaveContents* live, const LiveBattle* battle,
            const std::vector<BlockGroup>* partnerBlocked = nullptr, const std::string& partnerName = "");

// ── Duo (Phase 7) ───────────────────────────────────────────────────────────────────────────────────────────────

// Duo-Seite: { status (= duo::Client::status()), mySlot, me: Seite | null, partner: Seite | null, mismatch: Text, wenn
// beide verschiedene Spiele spielen (dann keine Paare – duoLinks null), sonst leer }
// Seite = { slot, name, tid, badges, champion, playTime, live, battle, team: [Pokémon], boxed, dead, gone }
// Pokémon wie mon() (Felder für Kacheln und Steckbrief): key, nick, species, name, form, formName, sprite, female,
// egg, level, hp, maxHp, fainted, gender, status, shiny, fromBattle, types, metLocation, eggLocation, metLevel,
// metDate, ball, ballKey, own, dead, deathLevel. mySlot 0 (keine Session) → me/partner null.
// partnerLive = KP/Status des Partners aus dem Broadcast (nur übergeben, solange er online ist): ersetzt die
// gespeicherten Werte, live = true; battle = Partner kämpft. fromBattle ist hier immer false (der gespeicherte Stand
// zieht alle ≤ 30 s nach – ein Vergleich damit würde flackern).
json duoPage(const GameData& d, const json& status, const duo::Shared& shared, int mySlot, const duo::LiveTeam* partnerLive);

// Soul-Link-Paare für die Duo-Seite mit den Reitern Team | Box | Friedhof | Offen (Nico, 08.12.2026). Das eigene
// Pokémon steht immer unter „me“. Verknüpfungen = normale Paare + Shiny-Links (duo::Links; das Ziel eines Shiny-Links
// hat zwei Partner). Alles, was zusammenhängt, ist eine Soul-Link-Gruppe:
//   - Tod als Kette: stirbt eins, ist die ganze Gruppe tot (Friedhof); den eigenen Run trägt die App selbst nach
//     (duo::soulLinkFates).
//   - Team-Regel: Wer im Team ist, braucht genau einen Partner im Team (zwei Partner → nur einer darf mit).
// {
//   todo: Zahl am Reiter „Offen“ (= open.size()), pairs: Anzahl Verknüpfungen,
//   rows: { id: Zeile },                       alles, was die Schublade zeigen kann
//   byKey: { Schlüssel: [id] },                Zeilen je Pokémon (Team-Kachel antippen; zwei bei zwei Partnern)
//   partners: { Schlüssel: [Chip + { link: pair|shiny }] }   Partner jedes Team-Pokémon (beide Seiten), klein an der Kachel
//   marks: { Schlüssel: { kind: solo|team, text } }          Hinweis an der Kachel („Kein Partner“, „Partner nicht im
//                                              Team“, „Nur einer erlaubt“)
//   open: [Sache],                             Reiter „Offen“, eine Sache pro Problem
//   check: [id],                               automatische Paare „prüfen“ (lebend), darunter in „Offen“
//   box: [{ title: „Box 3“ | „Pension“ | „Nur bei <Partner>“, ids: [id] }]   Reiter „Box“: nach den eigenen Boxen,
//                                              Reihenfolge wie im Spiel (Paare, Shiny-Links, ohne Partner)
//   graves: [id], gravesSolo: [id],            Reiter „Friedhof“: tote Verknüpfungen bzw. tot ohne Partner, neueste zuerst
//   ignored: [id]                              nicht im Run
// }
// Zeile = { id, type: pair|shiny|solo|ignored, state: ok|team|dead|solo, loc, src: auto|check|manual|shiny|"", srcText,
//           me: Chip | null, partner: Chip | null, note, reason: soul::reasonName (nur solo) | "",
//           acts: [Knopf], lockNote: Text bei Shiny-Links | "" }
// Knopf = { act: confirm|pick|unlink|restore|ignore|link|revive|kill, a, b, text, kind: primary|normal|danger,
//           confirm?: { title, text, ok } } – pick = Partner-Auswahl für a öffnen, revive/kill = duo::fateAction (Tod im
//           Duo, confirm = Rückfrage vorher), sonst duo::linkAction(act, a, b)
// Sache = { kind: noPair|solo|team|both, title, text, me: [Chip + { sub, warn }], partner: [Chip + { sub, warn }],
//           chain: broken|pair|shiny, act: Knopf | null, rows: [id] } – noPair = eigenes und Partner-Pokémon im Team
//           ohne Partner (eine Sache, act „Verknüpfen“), solo = nur eins, team = Partner nicht im Team, both = zwei
//           Partner im Team; rows = Inhalt der Schublade („Anders …“), warn = das, was sich bewegen müsste
// Chip = { key, nick, species, form, sprite, female, egg, level, deathLevel, shiny, dead, linkDead, where, place } –
//        where „Team“ / „Box 3“ / „Tot · Soul Link“ …, place = Begegnungsort
// null ohne Session oder solange eine Seite fehlt.
json duoLinks(const GameData& d, const duo::Shared& shared, int mySlot);

// „Partner wählen“ für das Pokémon key (eigenes oder das des Partners), Kandidaten von der anderen Seite wie Hub
// openPicker: { self: Chip + { mine }, loc, current: Chip | null,
//   groups: [{ title, items: [Chip + { sub, lock }] }] } – lock = es wird ein Shiny-Link (fest, niemand verliert dabei
// seinen Partner; je Pokémon höchstens einer).
// {} = geht nicht (unbekannt, verschwunden, Shiny mit Shiny-Link, keine Session).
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

// input = { species, form, level, hp, falseSwipe, status: "none|sleep|other", firstTurn, dark, diving, caught, turn,
//           darkGrass, dexCaught (Gen 5: gefangene Arten) }
// → { catchRate, maxHp, balls: [{ key, name, probability, throws, note, multiplier }],
//     conditions: [{ key, label, hint }] (Schalter „besondere Lagen“, key = Feld im input), conditionsTitle,
//     dexSteps: [{ value, text }] (Gen 5: Auswahl „gefangene Arten“, sonst leer) };
//   unbekannte Art → {}
json catchChances(const GameData& d, const json& input);

// Auswahllisten des Schadensrechners: [{ value, text }] (Fähigkeiten zusätzlich pinch)
json natureOptions(const GameData& d);
json abilityOptions(const GameData& d, int species, int form);
json itemOptions(const GameData& d, int species, bool attacker);   // nur, was in der Generation wirkt
// Schadens-Attacken: leere Suche = was das Pokémon lernen kann, sonst alle passenden. [{ id, name, type, cat, power,
// varPower, learn }], lernbare zuerst, dann nach Stärke
json moveOptions(const GameData& d, int species, int form, const std::string& query);
// Eine Schadens-Attacke { id, name, type, cat, power, varPower, atkStat: "atk|spa|foeAtk" (Wert, mit dem angegriffen
// wird; foeAtk = Angriff des Ziels, Schmarotzer), defStat: "def|spd" (getroffener Wert, Psychoschock: def), note } –
// {}, wenn es keine ist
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
