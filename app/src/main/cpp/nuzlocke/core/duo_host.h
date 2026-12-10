// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Duo für eine App (Phase 7e): alles, was zwischen dem Protokoll (duo_client) und der Oberfläche liegt – für Android
// und Windows gleich, damit die heiklen Regeln nur einmal existieren:
//   - eigene Seite aus der Session bauen, nur aus der laufenden Spielstand-Kopie (Spielzeit läuft – nie der Ladepuffer
//     auf dem Titelbild, der kann alte Boxen haben, CLAUDE.md 12) und nur bei Platin,
//   - Soul Link „Tod = Tod“ (Nico, 08.12.2026): stirbt im Duo ein Pokémon, trägt jede App den Tod ihres Partners
//     selbst in ihren Run ein (duo::soulLinkFates → Session-Warteschlange), lebt er wieder, lebt es wieder,
//   - Ansichten als JSON (views::duoPage/duoLinks/duoPick) mit Zwischenspeicher,
//   - Paar- und Tod-Aktionen (duo::linkAction/fateAction).
// Das Netz macht die Plattform: takeRequests() ausführen, Antworten mit httpDone/ws… zurückmelden (wie duo::Client).
//
// Threads: tick() und alle Netz-Eingaben aus EINEM Thread (dem „Duo-Takt“ – Android: DuoTransport-Thread, Windows:
// UI-Thread), Reihenfolge zählt. Ansichten und Aktionen aus jedem Thread (eigener Mutex). Intern ruft keine Methode
// unter der Sperre eine andere sperrende auf (std::mutex ist nicht rekursiv – so hing Android einmal, CLAUDE.md 12).

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "nuzlocke/core/duo_client.h"
#include "nuzlocke/third_party/nlohmann/json.hpp"

namespace nuzlocke {

class GameData;
class Session;

namespace duo {

class Host
{
public:
    explicit Host(ClientConfig cfg);
    ~Host();

    // ── Duo-Takt (ein Thread) ──
    // Alle ≈ 250 ms (Unix-ms). session = Spiel, dessen Seite geteilt wird (nullptr = keins), data = ORIGINAL-Spieldaten
    // (wie der Run-Worker – die Seite enthält nur Nummern), gameCode = Spielcode der geladenen ROM (z. B. "CPUD").
    void tick(long long nowMs, Session* session, const GameData* data, const std::string& gameCode);
    std::vector<Request> takeRequests();
    void httpDone(int id, int status, const std::string& body);   // status 0 = keine Antwort
    void wsOpened(int conn);
    void wsMessage(int conn, const std::string& text);
    void wsClosed(int conn);

    // ── Bedienung (jeder Thread) ──
    void create();
    void join(const std::string& code);
    void leave();
    void clearError();
    // Paar ändern (duo::linkAction) → Pins/Locks an den Client. false = nicht erlaubt (festes Paar, unbekannt …).
    bool linkAction(const std::string& act, const std::string& a, const std::string& b);
    // Tod im Duo (duo::fateAction, act = kill|revive): eigene Pokémon über die Run-Warteschlange der session, die des
    // Partners als Auftrag an seine App. false = nichts zu tun.
    bool fateAction(const std::string& act, const std::string& a, const std::string& b, Session* session);

    // ── Ansichten (jeder Thread) ──
    // Gesperrte Arten des Partners (Phase 8 – im Soul Link gelten sie für beide) und sein Name; leer ohne Session oder
    // Partner. revision = Client-Revision (Zwischenspeicher des Aufrufers).
    struct PartnerBlocks
    {
        std::string name;
        std::map<int, std::string> blocked;
        uint64_t revision = 0;
    };
    PartnerBlocks partnerBlocks() const;
    // data = gezeigte Spieldaten (Original oder aus der ROM), dataRev = deren Revision (Zwischenspeicher).
    uint64_t revision() const;   // Client: steigt bei jeder sichtbaren Änderung (Status, Seiten, Partner-KP)
    nlohmann::json page(const GameData& data, uint64_t dataRev);       // views::duoPage
    // Paare (views::duoLinks): eigene Revision, steigt nur bei anderem Ergebnis (nicht bei jeder KP-Änderung des
    // Partners); null ohne Session/Partner
    uint64_t linksRevision(const GameData& data, uint64_t dataRev);
    nlohmann::json links(const GameData& data, uint64_t dataRev);
    nlohmann::json pick(const GameData& data, const std::string& key);   // views::duoPick, {} = geht nicht

private:
    void soulLinkTick(Session& session, long long nowMs);   // sperrt selbst – nie unter der Sperre aufrufen

    mutable std::mutex mutex_;   // schützt alles darunter
    std::unique_ptr<Client> client_;
    bool sideValid_ = false;                // eigene Seite schon einmal gebaut …
    uint64_t liveSeen_ = 0, runSeen_ = 0;   // … aus diesem Live-/Run-Stand …
    const Session* sideSession_ = nullptr;  // … und dieser Session
    bool pageValid_ = false;                // Zwischenspeicher page_: gilt für Client-Revision …
    uint64_t pageRev_ = 0, pageDataRev_ = 0; // … und Daten-Revision
    nlohmann::json page_;
    bool linksValid_ = false;
    uint64_t linksSeen_ = 0, linksSeenData_ = 0;
    uint64_t linksRev_ = 0;
    nlohmann::json links_;

    // Soul-Link-Tod – nur im Duo-Takt benutzt, deshalb ohne Sperre
    bool fatesValid_ = false;
    uint64_t fatesClientSeen_ = 0, fatesRunSeen_ = 0;
    std::map<std::string, long long> fatesQueued_;   // Schlüssel → wann eingereiht (nicht doppelt, bis der Run es hat)
};

} // namespace duo
} // namespace nuzlocke
