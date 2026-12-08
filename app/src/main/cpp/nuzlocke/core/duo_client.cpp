// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/duo_client.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

#include "nuzlocke/core/log.h"

namespace nuzlocke::duo {

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

int jint(const json& j, const char* key, int def)
{
    const auto it = j.find(key);
    if (it == j.end())
        return def;
    if (it->is_number_integer())
        return it->get<int>();
    return def;
}

long long jlong(const json& j, const char* key, long long def)
{
    const auto it = j.find(key);
    if (it == j.end())
        return def;
    if (it->is_number_integer())
        return it->get<long long>();
    if (it->is_string())   // Realtime liefert bigint je nach Version als Text
    {
        const std::string& s = it->get_ref<const std::string&>();
        if (!s.empty() && s.size() < 19 && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }))
            return std::stoll(s);
    }
    return def;
}

std::string jstr(const json& j, const char* key)
{
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

json parse(const std::string& text)
{
    return json::parse(text, nullptr, false);
}

// PostgREST-Fehler: { code: "P0001", message: "not_member", … } (raise exception im SQL)
bool rpcError(const std::string& body, const char* what)
{
    const json j = parse(body);
    return j.is_object() && jstr(j, "message").find(what) != std::string::npos;
}

bool netError(int status)
{
    return status == 0 || status == 408 || status == 429 || status >= 500;
}

// Fingerabdruck der eigenen Seite: ohne Spielzeit; ohne KP/Status = nur „echte“ Änderungen
std::string fingerprint(const Side& s, bool withHp)
{
    json j = sideToJson(s);
    j.erase("playTime");
    if (!withHp)
        for (json& m : j["mons"])
        {
            m.erase("hp");
            m.erase("maxHp");
            m.erase("status");
        }
    return j.dump();
}

std::string randomId()
{
    std::random_device rd;
    std::mt19937_64 gen((uint64_t(rd()) << 32) ^ rd());
    std::ostringstream s;
    s << std::hex << gen() << gen();
    return s.str().substr(0, 20);
}

const char* opName(int op)
{
    static const char* names[] = {"Anmelden", "Token auffrischen", "Erstellen", "Beitreten", "Verbinden", "Laden",
                                  "Speichern", "Lebenszeichen", "Verlassen"};
    return op >= 0 && op < 9 ? names[op] : "?";
}

} // namespace

// ── Live-Stand ──

json liveToJson(const LiveTeam& l)
{
    json party = json::array();
    for (const LiveMon& m : l.party)
    {
        json j = {{"key", m.key}, {"hp", m.hp}, {"maxHp", m.maxHp}, {"lv", m.level}};
        if (m.status)
            j["status"] = m.status;
        party.push_back(std::move(j));
    }
    json j = {{"party", std::move(party)}};
    if (l.battle)
        j["battle"] = true;
    return j;
}

std::optional<LiveTeam> liveFromJson(const json& j)
{
    if (!j.is_object())
        return std::nullopt;
    const auto party = j.find("party");
    if (party == j.end() || !party->is_array() || party->size() > 6)
        return std::nullopt;
    LiveTeam l;
    const auto battle = j.find("battle");
    l.battle = battle != j.end() && battle->is_boolean() && battle->get<bool>();
    auto in = [](const json& m, const char* k, int lo, int hi) {
        const int v = jint(m, k, lo);
        return v < lo || v > hi ? lo : v;
    };
    for (const json& m : *party)
    {
        if (!m.is_object())
            return std::nullopt;
        LiveMon lm;
        lm.key = jstr(m, "key");
        if (!validKey(lm.key))
            return std::nullopt;
        lm.maxHp = in(m, "maxHp", 0, 999);
        lm.hp = std::min(in(m, "hp", 0, 999), lm.maxHp);
        lm.status = in(m, "status", 0, 255);
        lm.level = in(m, "lv", 0, 100);
        l.party.push_back(std::move(lm));
    }
    return l;
}

LiveTeam liveFromSide(const Side& s, bool inBattle)
{
    LiveTeam l;
    l.battle = inBattle;
    for (const Mon& m : s.mons)
        if (m.area == "team" && l.party.size() < 6)
            l.party.push_back({m.key, m.hp, m.maxHp, m.status, m.level});
    return l;
}

// ── Client ──

Client::Client(ClientConfig cfg) : cfg_(std::move(cfg))
{
    while (!cfg_.url.empty() && cfg_.url.back() == '/')
        cfg_.url.pop_back();
    load();
    if (clientId_.empty())
    {
        clientId_ = randomId();
        persistDirty_ = true;
    }
}

Client::~Client()
{
    if (persistDirty_)
        persist();
}

void Client::bump()
{
    revision_++;
}

bool Client::busy(Op op) const
{
    for (const auto& kv : pending_)
        if (kv.second.op == op)
            return true;
    return false;
}

bool Client::authReady() const
{
    return !access_.empty() && !needSignup_ && (expiresAt_ == 0 || now_ < expiresAt_ - 10000);
}

void Client::send(Op op, const std::string& method, const std::string& path, const json* body)
{
    Request r;
    r.kind = Request::Kind::Http;
    r.id = nextId_++;
    r.method = method;
    r.url = cfg_.url + path;
    r.headers.push_back({"apikey", cfg_.anonKey});
    const bool auth = op == Op::Signup || op == Op::Refresh;
    r.headers.push_back({"Authorization", "Bearer " + (auth ? cfg_.anonKey : access_)});
    r.headers.push_back({"Accept", "application/json"});
    if (body)
    {
        r.headers.push_back({"Content-Type", "application/json"});
        r.body = body->dump();
    }
    pending_[r.id] = {op, sessionId_, {}, changeNo_};
    out_.push_back(std::move(r));
}

std::vector<Request> Client::takeRequests()
{
    std::vector<Request> out;
    out.swap(out_);
    return out;
}

// ── Bedienung ──

void Client::create()
{
    if (inSession() || wantCreate_ || !wantJoin_.empty())
        return;
    wantCreate_ = true;
    wishTries_ = 0;
    wishRetryAt_ = 0;
    busy_ = "create";
    error_.clear();
    bump();
    step();
}

void Client::join(const std::string& codeIn)
{
    if (inSession() || wantCreate_ || !wantJoin_.empty())
        return;
    std::string code;
    for (char c : codeIn)
        if (!std::isspace(static_cast<unsigned char>(c)))
            code += char(std::toupper(static_cast<unsigned char>(c)));
    const bool ok = !code.empty() && code.size() <= 12
        && std::all_of(code.begin(), code.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z'); });
    error_.clear();
    if (!ok)
    {
        error_ = "not_found";   // kein Versuch verschwenden (höchstens 10 Fehlversuche pro Stunde)
        bump();
        return;
    }
    wantJoin_ = code;
    wishTries_ = 0;
    wishRetryAt_ = 0;
    busy_ = "join";
    bump();
    step();
}

void Client::leave()
{
    if (wantCreate_ || !wantJoin_.empty())
    {
        wantCreate_ = false;
        wantJoin_.clear();
        busy_.clear();
        bump();
    }
    if (!inSession())
        return;
    if (authReady())
    {
        const json body = {{"p_session", sessionId_}};
        send(Op::Leave, "POST", "/rest/v1/rpc/duo_leave_session", &body);
    }
    Log::write("Duo: Session " + code_ + " verlassen");
    stop();
    persist();
}

void Client::clearError()
{
    if (!error_.empty())
    {
        error_.clear();
        bump();
    }
}

void Client::stop()
{
    closeSocket();
    sessionId_.clear();
    slot_ = 0;
    joined_ = fresh_ = dirty_ = false;
    pushAt_ = NEVER;
    rev_ = -1;
    base_.reset();
    shared_ = Shared{};
    savedMajor_.clear();
    savedMinor_.clear();
    partnerLive_.reset();
    liveSent_.reset();
    identityChangedAt_ = -1;
    wsFailures_ = 0;
    wsRetryAt_ = 0;
    persistDirty_ = true;
    bump();
}

void Client::lost(const std::string& error)
{
    Log::write("Duo: Session " + code_ + " nicht mehr erreichbar (" + error + ")");
    stop();
    error_ = error;
    persist();
}

// Speichern planen: frühestens nach delay, eine schon früher geplante Zeit bleibt (sonst würden KP-Änderungen im
// Kampf das Speichern endlos verschieben – oder bei jeder Änderung sofort auslösen)
void Client::markDirty(long long delay)
{
    if (!dirty_)
        persistDirty_ = true;
    dirty_ = true;
    changeNo_++;
    pushAt_ = std::min(pushAt_, now_ + delay);
}

void Client::setMySide(const Side& side, bool inBattle)
{
    mySide_ = side;
    sideMajor_ = fingerprint(side, false);
    sideMinor_ = fingerprint(side, true);
    myLive_ = liveFromSide(side, inBattle);
    if (inSession() && (slot_ == 1 || slot_ == 2))
    {
        shared_.sides[size_t(slot_ - 1)] = side;
        if (sideMajor_ != savedMajor_)
            markDirty(SAVE_DELAY);
        else if (sideMinor_ != savedMinor_)
            markDirty(MINOR_DELAY);
        bump();
    }
    step();
}

void Client::setPins(const soul::Pins& pins, const std::set<std::string>& locks)
{
    if (!inSession())
        return;
    std::set<std::string> all = shared_.locks;
    all.insert(locks.begin(), locks.end());
    if (pins == shared_.pins && all == shared_.locks)
        return;
    shared_.pins = pins;
    shared_.locks = std::move(all);
    markDirty(PIN_DELAY);
    persistDirty_ = true;
    bump();
    step();
}

void Client::requestRevives(const std::map<std::string, long long>& revives)
{
    if (!inSession())
        return;
    bool changed = false;
    for (const auto& [key, ms] : revives)
        if (shared_.revives[key] < ms)
        {
            shared_.revives[key] = ms;
            changed = true;
        }
    if (!changed)
        return;
    markDirty(PIN_DELAY);
    persistDirty_ = true;
    bump();
    step();
}

bool Client::partnerOnline() const
{
    if (!chanJoined_ || (slot_ != 1 && slot_ != 2))
        return false;
    const int other = 3 - slot_;
    for (const auto& kv : presence_)
        for (const auto& m : kv.second)
            if (m.second == other)
                return true;
    return false;
}

json Client::status() const
{
    std::string state = "idle";
    if (inSession())
        state = joined_ && chanJoined_ ? "online" : "offline";
    else if (!busy_.empty())
        state = "busy";
    return {{"state", state}, {"busy", busy_}, {"error", error_}, {"code", inSession() ? code_ : std::string()},
            {"lastCode", code_}, {"slot", slot_}, {"partnerOnline", partnerOnline()}, {"pending", dirty_}};
}

// ── Ablauf ──

void Client::tick(long long nowMs)
{
    now_ = nowMs;
    step();
}

void Client::step()
{
    const bool needAuth = wantCreate_ || !wantJoin_.empty() || inSession();

    // 1. Anmeldung
    if (needAuth && !busy(Op::Signup) && !busy(Op::Refresh) && now_ >= authRetryAt_)
    {
        if (access_.empty() || needSignup_ || (expiresAt_ && now_ >= expiresAt_ - TOKEN_MARGIN && refresh_.empty()))
        {
            const json body = {{"data", json::object()}};
            send(Op::Signup, "POST", "/auth/v1/signup", &body);
        }
        else if (expiresAt_ && now_ >= expiresAt_ - TOKEN_MARGIN)
        {
            const json body = {{"refresh_token", refresh_}};
            send(Op::Refresh, "POST", "/auth/v1/token?grant_type=refresh_token", &body);
        }
    }

    if (authReady())
    {
        // 2. Wünsche aus der Oberfläche
        if (wantCreate_ && !busy(Op::Create) && now_ >= wishRetryAt_)
        {
            Shared s;
            s.lastWriter = clientId_;
            s.sides[0] = mySide_;   // wer erstellt, bekommt Platz 1
            const json body = {{"p_state", sharedToJson(s)}};
            send(Op::Create, "POST", "/rest/v1/rpc/duo_create_session", &body);
            pending_[nextId_ - 1].sent = body["p_state"].dump();
        }
        if (!wantJoin_.empty() && !busy(Op::Join) && now_ >= wishRetryAt_)
        {
            const json body = {{"p_code", wantJoin_}, {"p_slot", nullptr}, {"p_takeover", true}};
            send(Op::Join, "POST", "/rest/v1/rpc/duo_join_session", &body);
        }

        // 3. Session
        if (inSession() && !joined_)
        {
            // Mitgliedschaft bestätigen (über den Code wie im Hub). Neue Kennung: erst wenn der alte eigene Platz
            // 2 min still ist, darf er übernommen werden – vorher würde der Server evtl. den Platz des Partners geben.
            const bool takeover = identityChangedAt_ >= 0;
            const bool wait = takeover && now_ < identityChangedAt_ + 150000;
            if (!busy(Op::Connect) && now_ >= retryAt_ && !wait)
            {
                const json body = {{"p_code", code_}, {"p_slot", slot_}, {"p_takeover", takeover}};
                send(Op::Connect, "POST", "/rest/v1/rpc/duo_join_session", &body);
            }
        }
        else if (inSession())
        {
            if (!fresh_ && !busy(Op::Fetch) && !busy(Op::Save) && now_ >= retryAt_)
                send(Op::Fetch, "GET", "/rest/v1/duo_sessions?id=eq." + sessionId_ + "&select=state,rev", nullptr);
            if (fresh_ && dirty_ && now_ >= pushAt_ && now_ >= retryAt_ && !busy(Op::Save) && !busy(Op::Fetch))
            {
                Shared s = shared_;
                s.lastWriter = clientId_;
                const json body = {{"p_session", sessionId_}, {"p_state", sharedToJson(s)}, {"p_rev", std::max(rev_, 0LL)}};
                send(Op::Save, "POST", "/rest/v1/rpc/duo_save_state", &body);
                pending_[nextId_ - 1].sent = body["p_state"].dump();
                pushAt_ = NEVER;   // was während des Speicherns dazukommt, plant markDirty neu
            }
            if (now_ >= touchAt_ && !busy(Op::Touch))
            {
                touchAt_ = now_ + TOUCH_EVERY;
                const json body = {{"p_session", sessionId_}};
                send(Op::Touch, "POST", "/rest/v1/rpc/duo_touch", &body);
            }

            // Realtime
            if (conn_ == 0 && now_ >= wsRetryAt_)
            {
                std::string ws = cfg_.url;
                if (ws.rfind("https://", 0) == 0)
                    ws = "wss://" + ws.substr(8);
                else if (ws.rfind("http://", 0) == 0)
                    ws = "ws://" + ws.substr(7);
                conn_ = nextId_++;
                wsOpen_ = chanJoined_ = false;
                Request r;
                r.kind = Request::Kind::WsOpen;
                r.id = conn_;
                r.url = ws + "/realtime/v1/websocket?apikey=" + cfg_.anonKey + "&vsn=1.0.0";
                out_.push_back(std::move(r));
            }
            if (wsOpen_ && !chanJoined_ && joinRef_.empty())
            {
                json changes = json::array({{{"event", "UPDATE"}, {"schema", "public"}, {"table", "duo_sessions"},
                                             {"filter", "id=eq." + sessionId_}}});
                const json payload = {
                    {"config", {{"broadcast", {{"ack", false}, {"self", false}}},
                                {"presence", {{"key", clientId_}, {"enabled", true}}},
                                {"postgres_changes", std::move(changes)},
                                {"private", false}}},
                    {"access_token", access_}};
                joinRef_ = std::to_string(++ref_);
                tokenSent_ = access_;
                out_.push_back({Request::Kind::WsSend, conn_, {}, {}, {},
                                json{{"topic", topic()}, {"event", "phx_join"}, {"payload", payload},
                                     {"ref", joinRef_}, {"join_ref", joinRef_}}.dump()});
            }
            if (chanJoined_ && tokenSent_ != access_)
            {
                tokenSent_ = access_;
                wsSend("access_token", {{"access_token", access_}});
            }
            if (chanJoined_)
                sendLive();
        }
    }

    // Heartbeat (auch während des Kanal-Beitritts)
    if (conn_ && wsOpen_ && now_ >= heartbeatAt_)
    {
        if (heartbeatPending_)
        {
            Log::write("Duo: Realtime antwortet nicht – neu verbinden");
            closeSocket();
        }
        else
        {
            heartbeatAt_ = now_ + HEARTBEAT_EVERY;
            heartbeatRef_ = std::to_string(++ref_);
            heartbeatPending_ = true;
            out_.push_back({Request::Kind::WsSend, conn_, {}, {}, {},
                            json{{"topic", "phoenix"}, {"event", "heartbeat"}, {"payload", json::object()},
                                 {"ref", heartbeatRef_}, {"join_ref", nullptr}}.dump()});
        }
    }

    if (persistDirty_ && now_ >= persistAt_)
        persist();
}

void Client::httpDone(int id, int status, const std::string& body)
{
    const auto it = pending_.find(id);
    if (it == pending_.end())
        return;
    const Pending p = std::move(it->second);
    pending_.erase(it);
    handle(p, status, body);
    step();
}

void Client::authFailed(int status, const std::string& body)
{
    (void)body;
    // 401 bei einer Anfrage: Token abgelaufen → auffrischen. Hilft das dreimal nicht, neu anmelden.
    if (status == 401)
    {
        expiresAt_ = 1;
        if (++authErrors_ >= 3)
        {
            Log::write("Duo: Anmeldung wird nicht mehr angenommen – neue Anmeldung");
            needSignup_ = true;
            authErrors_ = 0;
        }
    }
}

void Client::handle(const Pending& p, int status, const std::string& body)
{
    const bool ok = status >= 200 && status < 300;
    const json data = ok ? parse(body) : json();
    const bool sameSession = p.session == sessionId_;

    switch (p.op)
    {
    case Op::Signup:
    case Op::Refresh:
    {
        if (ok && data.is_object() && !jstr(data, "access_token").empty())
        {
            const std::string user = data.contains("user") && data["user"].is_object() ? jstr(data["user"], "id") : "";
            if (p.op == Op::Signup)
            {
                Log::write("Duo: angemeldet (anonym)");
                if (inSession() && !userId_.empty() && user != userId_)
                {
                    // Neue Kennung mitten in einer Session: Platz erst nach 2 min Stille übernehmen (step)
                    identityChangedAt_ = now_;
                    joined_ = false;
                    closeSocket();
                }
            }
            access_ = jstr(data, "access_token");
            refresh_ = jstr(data, "refresh_token");
            if (!user.empty())
                userId_ = user;
            const long long expiresIn = jlong(data, "expires_in", 3600);
            expiresAt_ = now_ + std::max(60LL, expiresIn) * 1000;
            needSignup_ = false;
            authErrors_ = 0;
            persist();   // Auffrischen macht das alte Token ungültig → sofort sichern
        }
        else if (p.op == Op::Refresh && !netError(status))
        {
            Log::write("Duo: Token nicht mehr gültig (" + std::to_string(status) + ") – neue Anmeldung");
            needSignup_ = true;
        }
        else
        {
            Log::write(std::string("Duo: ") + opName(int(p.op)) + " fehlgeschlagen (" + std::to_string(status) + ")");
            authRetryAt_ = now_ + (netError(status) ? RETRY_DELAY : 60000);
            const bool wish = wantCreate_ || !wantJoin_.empty();
            if (wish && netError(status) && wishTries_ < WISH_TRIES)
            {
                wishTries_++;
                authRetryAt_ = now_ + WISH_RETRY;   // kurzer Aussetzer? still nochmal
            }
            // Wer gerade auf Erstellen/Beitreten wartet, bekommt sonst sofort eine Antwort
            else if (wish)
            {
                wantCreate_ = false;
                wantJoin_.clear();
                busy_.clear();
                error_ = netError(status) ? "offline" : "failed";
            }
        }
        bump();
        return;
    }

    case Op::Create:
    case Op::Join:
    {
        const bool wanted = p.op == Op::Create ? wantCreate_ : !wantJoin_.empty();
        if (status == 401)
        {
            authFailed(status, body);   // Wunsch bleibt stehen → nach dem Auffrischen erneut
            return;
        }
        if (wanted && netError(status) && wishTries_ < WISH_TRIES)
        {
            wishTries_++;
            wishRetryAt_ = now_ + WISH_RETRY;   // Wunsch bleibt stehen → still nochmal
            Log::write(std::string("Duo: ") + opName(int(p.op)) + " – keine Antwort (" + std::to_string(status) + "), neuer Versuch");
            return;
        }
        if (p.op == Op::Create)
            wantCreate_ = false;
        else
            wantJoin_.clear();
        busy_.clear();
        bump();
        const bool valid = ok && data.is_object() && data.contains("id") && data["id"].is_string();
        if (valid && !wanted)
        {
            // Inzwischen abgebrochen → gleich wieder raus
            const json b = {{"p_session", data["id"]}};
            send(Op::Leave, "POST", "/rest/v1/rpc/duo_leave_session", &b);
            return;
        }
        if (!ok)
        {
            error_ = rpcError(body, "too_many_attempts") ? "too_many" : netError(status) ? "offline" : "failed";
            Log::write(std::string("Duo: ") + opName(int(p.op)) + " fehlgeschlagen (" + std::to_string(status) + ")");
            return;
        }
        if (data.is_null())
        {
            error_ = "not_found";
            return;
        }
        if (data.is_object() && data.contains("full"))
        {
            error_ = "full";
            return;
        }
        if (!valid)
        {
            error_ = "failed";
            return;
        }
        if (p.op == Op::Join)
        {
            // Session der Website? Die würde unsere Felder beim Speichern wegwerfen (duo_state.h) → wieder raus
            const json st = data.contains("state") ? data["state"] : json::object();
            if (!sharedFromJson(st))
            {
                const json b = {{"p_session", data["id"]}};
                send(Op::Leave, "POST", "/rest/v1/rpc/duo_leave_session", &b);
                error_ = "website";
                return;
            }
            enter(data, std::nullopt);
        }
        else
            enter(data, parse(p.sent));
        return;
    }

    case Op::Connect:
    {
        if (!sameSession)
            return;
        if (status == 401)
        {
            authFailed(status, body);
            return;
        }
        if (!ok)
        {
            if (rpcError(body, "too_many_attempts"))
            {
                lost("too_many");
                return;
            }
            retryAt_ = now_ + RETRY_DELAY;
            bump();
            return;
        }
        if (data.is_null())
        {
            lost("not_found");
            return;
        }
        if (data.is_object() && data.contains("full"))
        {
            if (identityChangedAt_ >= 0 && now_ < identityChangedAt_ + TAKEOVER_WAIT)
            {
                retryAt_ = now_ + 30000;
                return;
            }
            lost("lost");   // Platz wurde von einem anderen Gerät übernommen
            return;
        }
        if (!data.is_object() || !data.contains("id"))
        {
            retryAt_ = now_ + RETRY_DELAY;
            return;
        }
        enter(data, std::nullopt);
        return;
    }

    case Op::Fetch:
    {
        if (!sameSession)
            return;
        if (status == 401)
        {
            authFailed(status, body);
            return;
        }
        if (!ok || !data.is_array())
        {
            retryAt_ = now_ + RETRY_DELAY;
            return;
        }
        if (data.empty())
        {
            // Nichts zu sehen = nicht mehr Mitglied (Platz übernommen?) → neu beitreten
            joined_ = false;
            bump();
            return;
        }
        const json& row = data[0];
        const long long rev = jlong(row, "rev", -1);
        if (rev_ < 0 || rev != rev_ || !base_)
            receive(row.contains("state") ? row["state"] : json(), rev);
        fresh_ = true;
        retryAt_ = 0;
        bump();
        return;
    }

    case Op::Save:
    {
        if (!sameSession)
            return;
        if (status == 401)
        {
            authFailed(status, body);
            pushAt_ = now_;   // mit frischem Token gleich nochmal
            return;
        }
        if (!ok)
        {
            fresh_ = false;
            pushAt_ = now_;   // nach dem Neuladen gleich wieder (retryAt_ bremst)
            if (rpcError(body, "not_member"))
                joined_ = false;
            else if (rpcError(body, "bad_state"))
            {
                Log::write("Duo: Stand wurde abgelehnt (zu groß?) – nächster Versuch in 1 min");
                retryAt_ = now_ + 60000;
            }
            else
                retryAt_ = now_ + RETRY_DELAY;
            bump();
            return;
        }
        if (data.is_object() && data.contains("ok") && data["ok"].is_boolean() && data["ok"].get<bool>())
        {
            const auto sent = sharedFromJson(parse(p.sent));
            if (sent)
            {
                base_ = *sent;
                if (slot_ == 1 || slot_ == 2)
                {
                    const auto& mine = sent->sides[size_t(slot_ - 1)];
                    savedMajor_ = mine ? fingerprint(*mine, false) : std::string();
                    savedMinor_ = mine ? fingerprint(*mine, true) : std::string();
                }
            }
            rev_ = jlong(data, "rev", rev_);
            if (p.changeNo == changeNo_)
            {
                dirty_ = false;
                pushAt_ = NEVER;
            }
            // sonst kam während des Speicherns noch etwas dazu – pushAt_ hat markDirty schon geplant
            persistDirty_ = true;
            bump();
        }
        else if (data.is_object() && data.contains("state"))
        {
            Log::write("Duo: gleichzeitig gespeichert – Stände werden zusammengeführt");
            receive(data["state"], jlong(data, "rev", -1));   // zusammenführen, danach erneut speichern
        }
        return;
    }

    case Op::Touch:
        if (!sameSession)
            return;
        if (status == 401)
            authFailed(status, body);
        else if (ok && data.is_boolean() && !data.get<bool>())
        {
            joined_ = false;   // nicht mehr Mitglied → neu beitreten (ohne jemanden abzulösen)
            bump();
        }
        return;

    case Op::Leave:
        return;
    }
}

void Client::enter(const json& data, const std::optional<json>& sentState)
{
    const std::string id = jstr(data, "id");
    const int slot = jint(data, "slot", 0);
    if (id.empty() || (slot != 1 && slot != 2))
    {
        error_ = "failed";
        bump();
        return;
    }
    if (id != sessionId_)
    {
        closeSocket();
        base_.reset();
        rev_ = -1;
        partnerLive_.reset();
        wsFailures_ = 0;
        wsRetryAt_ = 0;
        Log::write("Duo: in Session " + jstr(data, "code") + " als Spieler " + std::to_string(slot));
    }
    sessionId_ = id;
    code_ = jstr(data, "code");
    slot_ = slot;
    joined_ = true;
    identityChangedAt_ = -1;
    error_.clear();
    retryAt_ = 0;
    touchAt_ = now_ + TOUCH_EVERY;
    receive(sentState ? *sentState : (data.contains("state") ? data["state"] : json::object()), jlong(data, "rev", -1));
    fresh_ = true;
    persistDirty_ = true;
    persist();
    bump();
}

void Client::receive(const json& rawIn, long long rev)
{
    const json raw = rawIn.is_string() ? parse(rawIn.get<std::string>()) : rawIn;
    const auto server = sharedFromJson(raw);
    if (!server)
        return;   // fremder Stand (Website) – nichts übernehmen
    const size_t mine = size_t(slot_ - 1);
    if (dirty_)
    {
        shared_ = merge(base_ ? &*base_ : nullptr, shared_, *server, slot_);
        markDirty(PIN_DELAY);   // der zusammengeführte Stand muss noch geschrieben werden
    }
    else
    {
        shared_ = *server;
        if (mySide_ && (slot_ == 1 || slot_ == 2))
            shared_.sides[mine] = mySide_;   // eigene Seite ist immer die von diesem Gerät
    }
    base_ = *server;
    rev_ = rev;
    if (slot_ == 1 || slot_ == 2)
    {
        const auto& db = server->sides[mine];
        savedMajor_ = db ? fingerprint(*db, false) : std::string();
        savedMinor_ = db ? fingerprint(*db, true) : std::string();
        if (mySide_ && !dirty_)
        {
            if (sideMajor_ != savedMajor_)
                markDirty(SAVE_DELAY);
            else if (sideMinor_ != savedMinor_)
                markDirty(MINOR_DELAY);
        }
    }
    persistDirty_ = true;
    bump();
}

// ── Realtime ──

std::string Client::topic() const
{
    return "realtime:pokehub-duo-" + sessionId_;
}

void Client::wsSend(const std::string& event, const json& payload, const std::string& topicIn)
{
    if (!conn_ || !wsOpen_)
        return;
    const std::string ref = std::to_string(++ref_);
    out_.push_back({Request::Kind::WsSend, conn_, {}, {}, {},
                    json{{"topic", topicIn.empty() ? topic() : topicIn}, {"event", event}, {"payload", payload},
                         {"ref", ref}, {"join_ref", joinRef_}}.dump()});
}

void Client::sendLive()
{
    if (!myLive_ || (liveSent_ && *liveSent_ == *myLive_) || now_ < liveAt_)
        return;
    json p = liveToJson(*myLive_);
    p["slot"] = slot_;
    wsSend("broadcast", {{"type", "broadcast"}, {"event", "live"}, {"payload", std::move(p)}});
    liveSent_ = myLive_;
    liveAt_ = now_ + LIVE_EVERY;
}

void Client::closeSocket()
{
    if (!conn_)
        return;
    Request r;
    r.kind = Request::Kind::WsClose;
    r.id = conn_;
    out_.push_back(std::move(r));
    socketGone();
}

void Client::wsOpened(int conn)
{
    if (conn != conn_ || !conn)
        return;
    wsOpen_ = true;
    heartbeatPending_ = false;
    heartbeatAt_ = now_ + HEARTBEAT_EVERY;
    step();
}

void Client::wsClosed(int conn)
{
    if (conn != conn_ || !conn)
        return;
    socketGone();
    step();
}

void Client::socketGone()
{
    if (chanJoined_)
        Log::write("Duo: Realtime-Verbindung getrennt");
    conn_ = 0;
    wsOpen_ = chanJoined_ = heartbeatPending_ = false;
    joinRef_.clear();
    presence_.clear();
    liveSent_.reset();
    fresh_ = false;   // erst neu laden, bevor wieder geschrieben wird (wie Hub)
    static const long long backoff[] = {1000, 2000, 5000, 10000};
    wsRetryAt_ = now_ + backoff[std::min(wsFailures_, 3)];
    wsFailures_++;
    bump();
}

void Client::wsMessage(int conn, const std::string& text)
{
    if (conn != conn_ || !conn)
        return;
    const json msg = parse(text);
    if (msg.is_object())
        onWs(msg);
    step();
}

void Client::onWs(const json& msg)
{
    const std::string event = jstr(msg, "event");
    const std::string top = jstr(msg, "topic");
    const std::string ref = jstr(msg, "ref");
    const json payload = msg.contains("payload") ? msg["payload"] : json::object();

    if (event == "phx_reply")
    {
        const std::string st = payload.is_object() ? jstr(payload, "status") : "";
        if (ref == heartbeatRef_ && !ref.empty())
        {
            heartbeatPending_ = false;
            return;
        }
        if (ref == joinRef_ && !ref.empty() && top == topic())
        {
            if (st == "ok")
            {
                chanJoined_ = true;
                wsFailures_ = 0;
                Log::write("Duo: Realtime verbunden");
                wsSend("presence", {{"type", "presence"}, {"event", "track"}, {"payload", {{"slot", slot_}}}});
                liveSent_.reset();
                fresh_ = false;   // Änderungen aus der Zeit ohne Verbindung nachladen
            }
            else
            {
                const std::string why = payload.is_object() && payload.contains("response") ? payload["response"].dump() : "";
                Log::write("Duo: Realtime-Kanal abgelehnt: " + why);
                std::string lower = why;
                std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
                if (lower.find("token") != std::string::npos || lower.find("jwt") != std::string::npos)
                    authFailed(401, why);   // Token abgelaufen/abgelehnt → auffrischen, dann neuer Versuch
                closeSocket();
            }
            bump();
            return;
        }
        if (st != "ok" && payload.is_object())
            Log::write("Duo: Realtime-Antwort " + st + ": " + payload.dump().substr(0, 200));
        return;
    }
    if (top != topic())
        return;

    if (event == "postgres_changes")
    {
        const json& d = payload.is_object() && payload.contains("data") ? payload["data"] : json();
        if (!d.is_object() || jstr(d, "type") != "UPDATE")
            return;
        const json& rec = d.contains("record") ? d["record"] : json();
        if (!rec.is_object() || jstr(rec, "id") != sessionId_)
            return;
        const long long rev = jlong(rec, "rev", -1);
        json state = rec.contains("state") ? rec["state"] : json();
        if (state.is_string())
            state = parse(state.get<std::string>());
        if (state.is_object() && jstr(state, "lastWriter") == clientId_)
            return;   // eigenes Echo
        if (rev >= 0 && rev_ >= 0 && rev <= rev_)
            return;   // schon bekannt
        const bool errors = d.contains("errors") && !d["errors"].is_null();
        if (!state.is_object() || errors || rev < 0)
        {
            fresh_ = false;   // zu groß oder unvollständig → selbst laden
            bump();
            return;
        }
        receive(state, rev);
        return;
    }
    if (event == "presence_state" || event == "presence_diff")
    {
        const bool before = partnerOnline();
        auto metas = [](const json& entry) {
            std::vector<std::pair<std::string, int>> out;
            if (entry.is_object() && entry.contains("metas") && entry["metas"].is_array())
                for (const json& m : entry["metas"])
                    if (m.is_object())
                        out.push_back({jstr(m, "phx_ref"), jint(m, "slot", 0)});
            return out;
        };
        if (event == "presence_state")
        {
            presence_.clear();
            if (payload.is_object())
                for (auto it = payload.begin(); it != payload.end(); ++it)
                    presence_[it.key()] = metas(it.value());
        }
        else if (payload.is_object())
        {
            if (payload.contains("joins") && payload["joins"].is_object())
                for (auto it = payload["joins"].begin(); it != payload["joins"].end(); ++it)
                    for (const auto& m : metas(it.value()))
                        presence_[it.key()].push_back(m);
            if (payload.contains("leaves") && payload["leaves"].is_object())
                for (auto it = payload["leaves"].begin(); it != payload["leaves"].end(); ++it)
                {
                    auto& list = presence_[it.key()];
                    for (const auto& m : metas(it.value()))
                        list.erase(std::remove_if(list.begin(), list.end(),
                                                  [&](const auto& x) { return x.first == m.first; }),
                                   list.end());
                    if (list.empty())
                        presence_.erase(it.key());
                }
        }
        const bool after = partnerOnline();
        if (after && !before)
            liveSent_.reset();   // Partner (wieder) da → eigenes Team gleich schicken
        if (after != before)
            Log::write(after ? "Duo: Partner ist online" : "Duo: Partner ist offline");
        bump();
        return;
    }
    if (event == "broadcast")
    {
        if (!payload.is_object() || jstr(payload, "event") != "live" || !payload.contains("payload"))
            return;
        const json& p = payload["payload"];
        if (!p.is_object() || jint(p, "slot", 0) != 3 - slot_)
            return;
        if (auto live = liveFromJson(p))
        {
            partnerLive_ = std::move(live);
            bump();
        }
        return;
    }
    if (event == "phx_error" || event == "phx_close")
    {
        if (chanJoined_ || !joinRef_.empty())
        {
            Log::write("Duo: Realtime-Kanal " + event + " – neu verbinden");
            closeSocket();
        }
        return;
    }
    if (event == "system" && payload.is_object() && jstr(payload, "status") == "error")
        Log::write("Duo: Realtime meldet: " + jstr(payload, "message"));
}

// ── Datei ──

void Client::load()
{
    if (cfg_.storePath.empty())
        return;
    std::ifstream in(fs::u8path(cfg_.storePath), std::ios::binary);
    if (!in)
        return;
    std::stringstream buf;
    buf << in.rdbuf();
    const json j = parse(buf.str());
    if (!j.is_object())
    {
        Log::write("Duo: Datei unlesbar, wird ersetzt: " + cfg_.storePath);
        return;
    }
    clientId_ = jstr(j, "clientId");
    if (j.contains("auth") && j["auth"].is_object())
    {
        const json& a = j["auth"];
        access_ = jstr(a, "access");
        refresh_ = jstr(a, "refresh");
        userId_ = jstr(a, "user");
        expiresAt_ = jlong(a, "expiresAt", 0);
    }
    code_ = jstr(j, "lastCode");
    if (j.contains("session") && j["session"].is_object())
    {
        const json& s = j["session"];
        const std::string id = jstr(s, "id");
        const int slot = jint(s, "slot", 0);
        if (!id.empty() && (slot == 1 || slot == 2))
        {
            sessionId_ = id;
            code_ = jstr(s, "code");
            slot_ = slot;
            rev_ = jlong(j, "rev", -1);
            if (j.contains("base"))
                if (auto b = sharedFromJson(j["base"]))
                    base_ = std::move(b);
            if (j.contains("state"))
                if (auto st = sharedFromJson(j["state"]))
                    shared_ = std::move(*st);
            dirty_ = j.contains("dirty") && j["dirty"].is_boolean() && j["dirty"].get<bool>() && base_;
            pushAt_ = dirty_ ? 0 : NEVER;
            if (base_ && (slot_ == 1 || slot_ == 2) && base_->sides[size_t(slot_ - 1)])
            {
                savedMajor_ = fingerprint(*base_->sides[size_t(slot_ - 1)], false);
                savedMinor_ = fingerprint(*base_->sides[size_t(slot_ - 1)], true);
            }
            Log::write("Duo: Session " + code_ + " (Spieler " + std::to_string(slot_) + ") wird fortgesetzt");
        }
    }
}

void Client::persist()
{
    persistDirty_ = false;
    persistAt_ = now_ + PERSIST_EVERY;
    if (cfg_.storePath.empty())
        return;
    json j = {{"v", 1}, {"clientId", clientId_}, {"lastCode", code_},
              {"auth", {{"access", access_}, {"refresh", refresh_}, {"user", userId_}, {"expiresAt", expiresAt_}}}};
    if (inSession())
    {
        j["session"] = {{"id", sessionId_}, {"code", code_}, {"slot", slot_}};
        j["rev"] = rev_;
        j["base"] = base_ ? sharedToJson(*base_) : json();
        j["state"] = sharedToJson(shared_);
        j["dirty"] = dirty_;
    }
    std::error_code ec;
    const fs::path file = fs::u8path(cfg_.storePath);
    if (file.has_parent_path())
        fs::create_directories(file.parent_path(), ec);
    const fs::path tmp = fs::u8path(cfg_.storePath + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << j.dump();
        if (!out)
        {
            Log::write("Duo: Datei nicht schreibbar: " + cfg_.storePath);
            return;
        }
    }
    fs::remove(file, ec);
    fs::rename(tmp, file, ec);
}

} // namespace nuzlocke::duo
