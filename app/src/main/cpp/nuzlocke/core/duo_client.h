// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Duo (Phase 7b): Verbindung zum Supabase des Hubs – als Zustandsautomat OHNE Netz. Die Plattform (Android: OkHttp,
// Windows: Qt) führt nur aus, was takeRequests() liefert (HTTP-Anfragen, WebSocket öffnen/senden/schließen), und
// meldet Antworten zurück. So ist das Protokoll einmal geschrieben und ohne Netz testbar (nuzlocke_check duoclient-test).
//
// Ablauf wie Hub Duo/main.js (CLAUDE.md 10):
//   - Anonyme Anmeldung (POST /auth/v1/signup), Token rechtzeitig auffrischen. Ohne Netz nie neu anmelden – sonst
//     entstünde eine zweite Kennung für dasselbe Gerät (nur wenn Supabase das Token ausdrücklich ablehnt).
//   - RPCs duo_create_session / duo_join_session / duo_save_state / duo_touch (45 s) / duo_leave_session
//     (supabase/duo-setup.sql im Hub). Gespeichert wird nur mit passender rev; sonst kommt der Stand der Datenbank
//     zurück → zusammenführen (duo::merge) → erneut speichern.
//   - Realtime (Phoenix-Protokoll vsn 1.0.0): ein Kanal je Session mit postgres_changes (UPDATE der eigenen Zeile),
//     Presence ({slot} – wer ist online) und Broadcast „live“ (KP/Status des Teams, auch im Kampf, höchstens 2/s).
//     Eigenes Echo über lastWriter ausfiltern. Nach jedem (Wieder-)Verbinden erst neu laden, dann schreiben.
//   - Eigene Seite: setMySide bei jedem neuen Live-Stand. Echte Änderungen werden nach 2 s gespeichert, reine
//     KP/Status-Änderungen spätestens nach 30 s (die laufen live über den Broadcast), Spielzeit allein nie.
//   - Anmeldung, Session, Platz, letzter Stand der Datenbank (für das Zusammenführen) und ausstehende Änderungen
//     liegen in storePath – nach einem Neustart geht es dort weiter.
//
// Nicht threadsicher: alle Aufrufe aus einem Thread (bzw. unter einem Mutex der Plattform). Kein Qt, kein melonDS.

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "nuzlocke/core/duo_state.h"
#include "nuzlocke/third_party/nlohmann/json.hpp"

namespace nuzlocke::duo {

// Supabase-Projekt des Hubs (öffentlich, steht auch in Hub Duo/main.js – Schutz über RLS, CLAUDE.md Regel 6)
inline constexpr const char* HUB_SUPABASE_URL = "https://lvyjqtpgeaoxaecduqxq.supabase.co";
inline constexpr const char* HUB_SUPABASE_ANON_KEY =
    "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJzdXBhYmFzZSIsInJlZiI6Imx2eWpxdHBnZWFveGFlY2R1cXhxIiwicm9sZSI6"
    "ImFub24iLCJpYXQiOjE3Nzk1NzYxMTgsImV4cCI6MjA5NTE1MjExOH0.KAPsEDAFZ2RC5p028wk2XC4Z2CifmoKm08jy_BjmgPM";

struct ClientConfig
{
    std::string url;            // https://<projekt>.supabase.co (ohne / am Ende)
    std::string anonKey;        // öffentlicher anon-Key (Schutz über RLS)
    std::string storePath;      // Datei für Anmeldung/Session/Stand; leer = nichts speichern
};

// Was die Plattform tun soll
struct Request
{
    enum class Kind { Http, WsOpen, WsSend, WsClose } kind = Kind::Http;
    int id = 0;                 // Http: Antwort mit httpDone(id, …) · Ws*: Nummer der Verbindung
    std::string method;         // Http: GET | POST
    std::string url;            // Http, WsOpen
    std::vector<std::pair<std::string, std::string>> headers;   // Http
    std::string body;           // Http (JSON oder leer), WsSend (Text)
};

// Live-Stand eines Teams (Broadcast „live“): KP und Status je Team-Pokémon
struct LiveMon
{
    std::string key;
    int hp = 0, maxHp = 0, status = 0, level = 0;
    bool operator==(const LiveMon& o) const
    {
        return key == o.key && hp == o.hp && maxHp == o.maxHp && status == o.status && level == o.level;
    }
};
struct LiveTeam
{
    bool battle = false;
    std::vector<LiveMon> party;
    bool operator==(const LiveTeam& o) const { return battle == o.battle && party == o.party; }
    bool operator!=(const LiveTeam& o) const { return !(*this == o); }
};
nlohmann::json liveToJson(const LiveTeam& l);
std::optional<LiveTeam> liveFromJson(const nlohmann::json& j);   // geprüft wie sideFromJson
LiveTeam liveFromSide(const Side& s, bool inBattle);              // Team-Pokémon der Seite

class Client
{
public:
    // Zeiten in Millisekunden
    static constexpr long long SAVE_DELAY = 2000;       // echte Änderung der eigenen Seite → speichern
    static constexpr long long MINOR_DELAY = 30000;     // nur KP/Status geändert → spätestens dann mitschreiben
    static constexpr long long PIN_DELAY = 400;         // Paar geändert (wie Hub)
    static constexpr long long RETRY_DELAY = 10000;     // Netzfehler → erneut versuchen (wie Hub)
    static constexpr long long TOUCH_EVERY = 45000;     // Lebenszeichen (wie Hub)
    static constexpr long long HEARTBEAT_EVERY = 25000; // Realtime-Heartbeat (wie supabase-js)
    static constexpr long long LIVE_EVERY = 500;        // Broadcast höchstens 2/s
    static constexpr long long TOKEN_MARGIN = 300000;   // Token 5 min vor Ablauf auffrischen
    static constexpr long long PERSIST_EVERY = 2000;    // Datei höchstens so oft schreiben
    static constexpr long long TAKEOVER_WAIT = 180000;  // neue Kennung: so lange auf den eigenen alten Platz warten
    static constexpr long long WISH_RETRY = 1500;       // Erstellen/Beitreten nach Netzfehler still wiederholen …
    static constexpr int WISH_TRIES = 2;                // … so oft, danach Fehler „offline“

    explicit Client(ClientConfig cfg);
    ~Client();

    // ── Bedienung ──
    void create();                          // neue Session, eigener Platz 1, Code vergibt der Server
    void join(const std::string& code);     // beitreten (6 Zeichen 0–9/A–Z, Groß/Klein egal)
    void leave();                           // Session verlassen (Stand bleibt in der Datenbank, Code bleibt gültig)
    void clearError();

    // Eigener Spielstand (bei jedem neuen Live-Stand; inBattle → Kennzeichen im Broadcast)
    void setMySide(const Side& side, bool inBattle);
    // Paare ändern (soul::link usw. auf einer Kopie von shared().pins); Locks kommen nur dazu, nie weg
    void setPins(const soul::Pins& pins, const std::set<std::string>& locks);
    // „Tod zurücknehmen“ für Pokémon des Partners (duo::fateAction → FateEdit::revives) – kommen nur dazu
    void requestRevives(const std::map<std::string, long long>& revives);

    // ── Eingaben der Plattform ──
    void tick(long long nowMs);             // regelmäßig (≈ 250 ms), auch ohne Session; zuerst aufrufen
    void httpDone(int id, int status, const std::string& body);   // status 0 = keine Antwort (Netz weg, Zeitüberschreitung)
    void wsOpened(int conn);
    void wsMessage(int conn, const std::string& text);
    void wsClosed(int conn);
    std::vector<Request> takeRequests();

    // ── Für die Oberfläche ──
    uint64_t revision() const { return revision_; }   // steigt bei jeder sichtbaren Änderung
    // { state: idle|busy|online|offline, busy: create|join|"" , error: "" | not_found | full | too_many | website |
    //   lost | failed, code, slot, partnerOnline, connected }
    nlohmann::json status() const;
    const Shared& shared() const { return shared_; }
    int mySlot() const { return slot_; }
    bool inSession() const { return !sessionId_.empty(); }
    bool partnerOnline() const;
    const std::optional<LiveTeam>& partnerLive() const { return partnerLive_; }
    const std::string& clientId() const { return clientId_; }

private:
    static constexpr long long NEVER = 1LL << 62;
    enum class Op { Signup, Refresh, Create, Join, Connect, Fetch, Save, Touch, Leave };
    struct Pending { Op op; std::string session; std::string sent; long long changeNo = 0; };

    void step();
    void send(Op op, const std::string& method, const std::string& path, const nlohmann::json* body);
    bool busy(Op op) const;
    bool authReady() const;
    void authFailed(int status, const std::string& body);
    void handle(const Pending& p, int status, const std::string& body);
    void enter(const nlohmann::json& data, const std::optional<nlohmann::json>& sentState);
    void receive(const nlohmann::json& raw, long long rev);
    void stop();
    void lost(const std::string& error);
    void markDirty(long long delay);
    void bump();

    // Realtime
    void wsSend(const std::string& event, const nlohmann::json& payload, const std::string& topic = {});
    void onWs(const nlohmann::json& msg);
    void closeSocket();
    void socketGone();
    std::string topic() const;
    void sendLive();

    // Speichern
    void load();
    void persist();

    ClientConfig cfg_;
    std::vector<Request> out_;
    long long now_ = 0;
    uint64_t revision_ = 1;
    int nextId_ = 1;
    std::map<int, Pending> pending_;

    // Anmeldung
    std::string clientId_, access_, refresh_, userId_;
    long long expiresAt_ = 0;               // ms (Unix)
    bool needSignup_ = false;               // Supabase hat das Token abgelehnt → neu anmelden
    long long identityChangedAt_ = -1;      // neue Kennung → Platz darf (nach 2 min Stille) übernommen werden
    long long authRetryAt_ = 0;
    int authErrors_ = 0;                    // 401 trotz frischem Token hintereinander

    // Wunsch aus der Oberfläche
    bool wantCreate_ = false;
    std::string wantJoin_;
    int wishTries_ = 0;                     // Netzfehler beim Erstellen/Beitreten: still nochmal (Supabase/Cloudflare
    long long wishRetryAt_ = 0;             // antwortet zeitweise mit 5xx, z. B. 526)
    std::string busy_, error_;

    // Session
    std::string sessionId_, code_;
    int slot_ = 0;
    bool joined_ = false;                   // Mitgliedschaft in diesem Lauf bestätigt
    bool fresh_ = false;                    // Stand der Datenbank seit dem letzten Verbindungsverlust geladen
    long long rev_ = -1;                    // -1 = unbekannt
    std::optional<Shared> base_;            // letzter bekannter Stand der Datenbank
    Shared shared_;                         // was wir zeigen/schreiben: Datenbank + eigene Seite + eigene Pins
    bool dirty_ = false;
    long long changeNo_ = 0;
    long long pushAt_ = NEVER;              // nächstes Speichern (NEVER = nichts geplant)
    long long retryAt_ = 0;
    long long touchAt_ = 0;

    // Eigene Seite
    std::optional<Side> mySide_;
    std::string sideMajor_, sideMinor_;     // Fingerabdrücke (ohne Spielzeit/KP bzw. ohne Spielzeit)
    std::string savedMajor_, savedMinor_;   // … der zuletzt gespeicherten eigenen Seite

    // Realtime
    int conn_ = 0;                          // Nummer der aktuellen Verbindung (0 = keine)
    bool wsOpen_ = false, chanJoined_ = false;
    int ref_ = 0;
    std::string joinRef_, heartbeatRef_;
    bool heartbeatPending_ = false;
    long long heartbeatAt_ = 0, wsRetryAt_ = 0;
    int wsFailures_ = 0;
    std::string tokenSent_;                 // Token, das der Kanal kennt
    std::map<std::string, std::vector<std::pair<std::string, int>>> presence_;   // Schlüssel → (phx_ref, Platz)

    // Live
    std::optional<LiveTeam> myLive_, liveSent_;
    long long liveAt_ = 0;
    std::optional<LiveTeam> partnerLive_;

    // Datei
    bool persistDirty_ = false;
    long long persistAt_ = 0;
};

} // namespace nuzlocke::duo
