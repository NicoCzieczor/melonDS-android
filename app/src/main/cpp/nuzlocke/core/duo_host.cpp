// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
// Beschreibung in duo_host.h. Herkunft: Duo-Teil von PokeHubAndroid.cpp (7c–7d), für Windows (7e) in den Kern gezogen.

#include "nuzlocke/core/duo_host.h"

#include <iterator>
#include <optional>
#include <utility>

#include "nuzlocke/core/encounters.h"
#include "nuzlocke/core/game_data.h"
#include "nuzlocke/core/game_module.h"
#include "nuzlocke/core/hub_views.h"
#include "nuzlocke/core/log.h"
#include "nuzlocke/core/save_block.h"
#include "nuzlocke/core/session.h"

namespace nuzlocke::duo {

Host::Host(ClientConfig cfg) : client_(std::make_unique<Client>(std::move(cfg))), page_(nlohmann::json::object()),
                               links_(nullptr)
{
}

Host::~Host() = default;

// ── Duo-Takt ────────────────────────────────────────────────────────────────────────────────────────────────────

void Host::tick(long long nowMs, Session* session, const GameData* data, const std::string& gameCode)
{
    // Eigene Seite neu bauen, wenn es einen neuen Live- oder Run-Stand gibt
    const uint64_t liveRev = session ? session->liveRevision() : 0;
    const uint64_t runRev = session ? session->runRevision() : 0;
    bool unchanged = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        unchanged = sideValid_ && session == sideSession_ && liveRev == liveSeen_ && runRev == runSeen_;
        if (unchanged)
            client_->tick(nowMs);
        sideValid_ = true;
        sideSession_ = session;
        liveSeen_ = liveRev;
        runSeen_ = runRev;
    }
    if (unchanged)
    {
        if (session)
            soulLinkTick(*session, nowMs);   // erst nach dem Freigeben – sperrt selbst
        return;
    }

    std::optional<Side> side;
    bool battle = false;
    if (session && data)
    {
        const Session::Live l = session->live();
        // Nur ein echter, laufender Spielstand des geladenen Spiels, gelesen mit dessen Daten
        const GameModule* game = moduleForCode(gameCode);
        if (l.save && l.status.state == LiveState::Live && l.status.ticking && game && l.save->game == game
            && data->game == game->key())
        {
            const SaveContents contents = readLive(*data, *l.save);
            const std::shared_ptr<const RunState> run = session->run();
            side = buildSide(contents, run.get());
            // Gesperrte Arten (Phase 8) – gelten im Soul Link für beide (CLAUDE.md 10.1)
            if (run && run->tid == side->tid && run->sid == side->sid)
                side->blocked = evaluateEncounters(*data, *run).groups;
            for (bool b : l.save->partyFromBattle)
                battle = battle || b;
        }
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (side)
            client_->setMySide(*side, battle);
        client_->tick(nowMs);
    }
    if (session)
        soulLinkTick(*session, nowMs);
}

// Stirbt im Duo ein Pokémon, stirbt sein Partner mit – ohne Bestätigen (Nico, 08.12.2026). Jede App trägt das für ihr
// eigenes Pokémon in ihren Run ein (Team-Seite, Friedhof, Verlauf); lebt der Partner wieder, lebt es wieder mit.
// Was zu tun ist, entscheidet duo::soulLinkFates, hier wird es nur in die Run-Warteschlange gegeben.
void Host::soulLinkTick(Session& session, long long nowMs)
{
    const uint64_t runRev = session.runRevision();
    Shared shared;
    int slot = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!client_->inSession())
            return;
        const uint64_t rev = client_->revision();
        if (fatesValid_ && rev == fatesClientSeen_ && runRev == fatesRunSeen_)
            return;
        fatesValid_ = true;
        fatesClientSeen_ = rev;
        fatesRunSeen_ = runRev;
        slot = client_->mySlot();
        shared = client_->shared();
    }
    const std::shared_ptr<const RunState> run = session.run();
    if (!run)
        return;
    for (auto it = fatesQueued_.begin(); it != fatesQueued_.end();)
        it = nowMs - it->second > 10000 ? fatesQueued_.erase(it) : std::next(it);

    const LinkFates f = soulLinkFates(shared, slot, *run);
    for (const auto& [key, partner] : f.kill)
        if (fatesQueued_.emplace(key, nowMs).second)
            session.soulLinkDeath(key, partner);
    for (const std::string& key : f.revive)
        if (fatesQueued_.emplace(key, nowMs).second)
            session.soulLinkRevive(key, 2);
    for (const std::string& key : f.reviveAsked)   // der Partner hat den Tod im Duo zurückgenommen
        if (fatesQueued_.emplace(key, nowMs).second)
            session.soulLinkRevive(key, 3);
}

std::vector<Request> Host::takeRequests()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return client_->takeRequests();
}

// Eingaben an den Client – alle gleich gebaut: sperren, weiterreichen
#define POKEHUB_HOST_CALL(expr)                         \
    do {                                                \
        std::lock_guard<std::mutex> lock(mutex_);       \
        client_->expr;                                  \
    } while (false)

void Host::httpDone(int id, int status, const std::string& body) { POKEHUB_HOST_CALL(httpDone(id, status, body)); }
void Host::wsOpened(int conn) { POKEHUB_HOST_CALL(wsOpened(conn)); }
void Host::wsMessage(int conn, const std::string& text) { POKEHUB_HOST_CALL(wsMessage(conn, text)); }
void Host::wsClosed(int conn) { POKEHUB_HOST_CALL(wsClosed(conn)); }
void Host::create() { POKEHUB_HOST_CALL(create()); }
void Host::join(const std::string& code) { POKEHUB_HOST_CALL(join(code)); }
void Host::leave() { POKEHUB_HOST_CALL(leave()); }
void Host::clearError() { POKEHUB_HOST_CALL(clearError()); }

#undef POKEHUB_HOST_CALL

// ── Aktionen ───────────────────────────────────────────────────────────────────────────────────────────────────

bool Host::linkAction(const std::string& act, const std::string& a, const std::string& b)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!client_->inSession())
        return false;
    const auto edit = duo::linkAction(client_->shared(), act, a, b);
    if (!edit)
    {
        Log::write("Paar ändern nicht erlaubt: " + act + " " + a + (b.empty() ? "" : " " + b));
        return false;
    }
    client_->setPins(edit->pins, edit->locks);
    return true;
}

bool Host::fateAction(const std::string& act, const std::string& a, const std::string& b, Session* session)
{
    std::optional<FateEdit> edit;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!client_->inSession())
            return false;
        edit = duo::fateAction(client_->shared(), client_->mySlot(), act, a, b);
        if (!edit)
        {
            Log::write("Tod im Duo – nichts zu tun: " + act + " " + a + (b.empty() ? "" : " " + b));
            return false;
        }
        if (!edit->revives.empty())
            client_->requestRevives(edit->revives);
    }
    // Eigene Pokémon über die Run-Warteschlange (wie auf der Team-Seite) – außerhalb der Sperre
    if (session)
    {
        for (const std::string& key : edit->killOwn)
            session->markDead(key);
        for (const std::string& key : edit->reviveOwn)
            session->reviveMon(key);
    }
    return true;
}

// ── Ansichten ──────────────────────────────────────────────────────────────────────────────────────────────────

uint64_t Host::revision() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return client_->revision();
}

Host::PartnerBlocks Host::partnerBlocks() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    PartnerBlocks out;
    out.revision = client_->revision();
    if (!client_->inSession())
        return out;
    const int slot = client_->mySlot();
    if (slot != 1 && slot != 2)
        return out;
    const auto& partner = client_->shared().sides[size_t(2 - slot)];
    if (partner && duo::sameGame(client_->shared()))   // Sperren aus einem anderen Spiel gelten nicht
    {
        out.name = partner->name;
        out.blocked = partner->blocked;
    }
    return out;
}

nlohmann::json Host::page(const GameData& data, uint64_t dataRev)
{
    // Aus dem Client nur kopieren (unter der Sperre), das JSON danach ohne Sperre bauen
    nlohmann::json status;
    Shared shared;
    std::optional<LiveTeam> partnerLive;
    int slot = 0;
    uint64_t rev = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        rev = client_->revision();
        if (pageValid_ && rev == pageRev_ && dataRev == pageDataRev_)
            return page_;
        status = client_->status();
        slot = client_->inSession() ? client_->mySlot() : 0;
        if (slot)
            shared = client_->shared();
        if (client_->partnerOnline())   // KP aus dem Broadcast nur, solange der Partner da ist
            partnerLive = client_->partnerLive();
    }
    nlohmann::json j = views::duoPage(data, status, shared, slot, partnerLive ? &*partnerLive : nullptr);
    std::lock_guard<std::mutex> lock(mutex_);
    pageValid_ = true;
    pageRev_ = rev;
    pageDataRev_ = dataRev;
    page_ = j;
    return j;
}

uint64_t Host::linksRevision(const GameData& data, uint64_t dataRev)
{
    Shared shared;
    int slot = 0;
    uint64_t rev = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        rev = client_->revision();
        if (linksValid_ && rev == linksSeen_ && dataRev == linksSeenData_)
            return linksRev_;
        slot = client_->inSession() ? client_->mySlot() : 0;
        if (slot)
            shared = client_->shared();
    }
    // Die Client-Revision steigt auch bei jeder KP-Änderung des Partners (Broadcast) – die Paare hängen daran nicht.
    // Deshalb vergleichen: die Oberfläche liest und zeichnet nur bei echten Änderungen neu.
    nlohmann::json j = views::duoLinks(data, shared, slot);
    std::lock_guard<std::mutex> lock(mutex_);
    linksValid_ = true;
    linksSeen_ = rev;
    linksSeenData_ = dataRev;
    if (j != links_)
    {
        links_ = std::move(j);
        linksRev_++;
    }
    return linksRev_;
}

nlohmann::json Host::links(const GameData& data, uint64_t dataRev)
{
    linksRevision(data, dataRev);
    std::lock_guard<std::mutex> lock(mutex_);
    return links_;
}

nlohmann::json Host::pick(const GameData& data, const std::string& key)
{
    Shared shared;
    int slot = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!client_->inSession())
            return nlohmann::json::object();
        slot = client_->mySlot();
        shared = client_->shared();
    }
    return views::duoPick(data, shared, slot, key);
}

} // namespace nuzlocke::duo
