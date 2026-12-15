// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/session.h"
#include "nuzlocke/core/encounters.h"
#include "nuzlocke/core/game_module.h"
#include "nuzlocke/core/log.h"
#include "nuzlocke/core/save_block.h"
#include "nuzlocke/core/tracker.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

namespace nuzlocke {

Session::~Session()
{
    stop();
}

void Session::stop()
{
    stopped.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(workMutex);
        stopWorker = true;
    }
    workCv.notify_one();
    if (worker.joinable())
        worker.join();   // wartet, bis der Worker seinen Lesevorgang beendet hat (wenige ms)
    tracker.flush();     // Worker steht → letzten Stand des Runs sichern
}

void Session::onFrame(const uint8_t* ram, uint32_t mask)
{
    auto copyRaw = [](const void* ctx, uint8_t* dst, size_t n) { std::memcpy(dst, ctx, n); };
    handleFrame(size_t(mask) + 1, false, "Main-RAM", copyRaw, ram);
}

void Session::onFrameCopy(size_t size, const std::function<void(uint8_t* dst)>& copy)
{
    auto copyFn = [](const void* ctx, uint8_t* dst, size_t) {
        (*static_cast<const std::function<void(uint8_t*)>*>(ctx))(dst);
    };
    handleFrame(size, true, "Spielspeicher", copyFn, &copy);
}

void Session::handleFrame(size_t size, bool measureCopy, const char* ramLabel,
                          void (*copy)(const void*, uint8_t*, size_t), const void* ctx)
{
    if (stopped.load(std::memory_order_acquire))
        return;
    const uint64_t n = frames.fetch_add(1, std::memory_order_relaxed);
    if (!loggedStart && size > 0)
    {
        loggedStart = true;
        Log::write(std::string("Modul aktiv – ") + ramLabel + " " + std::to_string(size / 1024) + " KB");
    }

    // Normalfall: niemand will eine Kopie → nur ein atomarer Lesezugriff pro Frame.
    if (size > 0 && copyRequested.load(std::memory_order_acquire))
    {
        std::lock_guard<std::mutex> lock(copyMutex);
        if (copyRequested.exchange(false))
        {
            std::vector<uint8_t> buf(size);
            copy(ctx, buf.data(), size);
            copyPromise.set_value(std::move(buf));
        }
    }

    // Live-Spielstand: alle READ_EVERY Frames eine Kopie für den Worker – nur, wenn er mit der letzten fertig ist
    if (n % READ_EVERY == READ_EVERY - 1 && !workPending.load(std::memory_order_acquire))
    {
        const GameModule* wanted = game.load(std::memory_order_acquire);
        const bool needSwitch = wanted != workerGameSeen.load(std::memory_order_acquire);
        if (!wanted && !needSwitch)
            return;   // kein unterstütztes Spiel → nichts kopieren
        if (wanted && size == 0 && !needSwitch)
            return;

        if (!worker.joinable())
            worker = std::thread(&Session::workerLoop, this);
        if (wanted && size > 0)
        {
            const auto t0 = measureCopy ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
            ramCopy.resize(size);   // gleiche Größe → kein neuer Speicher, nur kopieren
            copy(ctx, ramCopy.data(), size);
            ramCopyMs = measureCopy
                            ? std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()
                            : -1.0;
        }
        else
        {
            ramCopy.clear();
            ramCopyMs = -1.0;
        }
        ramFrame = n;
        {
            // Unter dem Mutex setzen, damit der Worker das Aufwecken nicht verpasst
            std::lock_guard<std::mutex> lock(workMutex);
            workPending.store(true, std::memory_order_release);
        }
        workCv.notify_one();
    }
}

void Session::workerLoop()
{
    for (;;)
    {
        {
            std::unique_lock<std::mutex> lock(workMutex);
            workCv.wait(lock, [this] { return stopWorker || workPending.load(std::memory_order_acquire); });
            if (stopWorker)
                return;
        }

        // Anderes Spiel geladen (oder das erste) → Suche, Kampf und Daten neu
        if (const GameModule* g = game.load(std::memory_order_acquire); g != workerGame)
            switchGame(g);
        if (!locator || ramCopy.empty())
        {
            workPending.store(false, std::memory_order_release);   // Spiel nicht unterstützt oder noch kein Speicher
            continue;
        }
        if (ramCopyMs >= 0.0)
        {
            copySamples++;
            copyBatch++;
            copyMsSum += ramCopyMs;
            if (ramCopyMs > copyMsMax)
                copyMsMax = ramCopyMs;
            if (copySamples == 10 || copyBatch >= 100)
            {
                char buf[128];
                std::snprintf(buf, sizeof buf, "Heap-Kopie %.1f MB: %.2f ms (max %.2f ms, %llu Kopien)",
                              ramCopy.size() / 1048576.0, copyMsSum / double(copyBatch), copyMsMax,
                              static_cast<unsigned long long>(copyBatch));
                Log::write(buf);
                copyBatch = 0;
                copyMsSum = 0.0;
                copyMsMax = 0.0;
            }
        }

        // Story-Marker und Karte mitbeobachten (Sieg/Ortswechsel sofort sehen, nicht erst bei der nächsten anderen Änderung)
        {
            std::shared_ptr<const GameData> data;
            DataProvider provider;
            {
                std::lock_guard<std::mutex> lock(liveMutex);
                data = gameData;
                if (!data)
                    provider = dataProvider;
            }
            if (!data && provider)   // noch keine Daten (Start, Provider später gesetzt) → jetzt holen
            {
                data = provider(*workerGame);
                std::lock_guard<std::mutex> lock(liveMutex);
                gameData = data;
            }
            if (data != watchedData)
            {
                watchedData = data;
                locator->watchGeneralBytes(data ? workerGame->watchedBytes(*data) : std::vector<size_t>{});
            }
        }
        const bool fresh = locator->update(ramCopy.data(), ramCopy.size(), ramFrame);
        // Kämpfe: mit den Team-Strukturen, die der Locator gerade gefunden hat (liest den RAM-Puffer, also vor der Rückgabe)
        const bool battleChanged = battles->update(ramCopy.data(), ramCopy.size(), locator->parties());
        endedBattle = battles->ended();
        std::string dumpDir;
        {
            std::lock_guard<std::mutex> lock(liveMutex);
            if (battleChanged)
            {
                battleNow = battles->current();
                battleRev.fetch_add(1, std::memory_order_release);
            }
            const LocatorStatus& s = locator->status();
            const bool statusChanged = s.state != liveNow.status.state || s.address != liveNow.status.address;
            liveNow.status = s;
            liveNow.save = locator->save();
            if (fresh || statusChanged)
                liveRev.fetch_add(1, std::memory_order_release);
            dumpDir = diagDir;
        }

        // Mitschnitt für die Forschung (liest den RAM-Puffer, also vor der Rückgabe)
        if (recording.load(std::memory_order_relaxed))
        {
            if (!recorderOn)
                Log::write("Mitschnitt an – Spiel " + workerGame->key() + (dumpDir.empty() ? ", ohne Dumps" : ", Dumps nach " + dumpDir));
            recorderOn = true;
            std::shared_ptr<const GameData> data;
            {
                std::lock_guard<std::mutex> lock(liveMutex);
                data = gameData;
            }
            const std::shared_ptr<const LiveSave> live = locator->save();
            recorder.update(*workerGame, data.get(), ramCopy.data(), ramCopy.size(), locator->parties(), live.get(),
                            ramFrame, dumpDir);
        }
        else if (recorderOn)
        {
            recorderOn = false;
            recorder.reset();
            Log::write("Mitschnitt aus");
        }

        // Fehlersuche: hängt der Stand, die RAM-Kopie für die Auswertung ohne Emulator sichern (Datei schreiben ist
        // hier im Worker erlaubt – nie im Emu-Thread)
        const int stuck = locator->unstableReads();
        if (!dumpDir.empty() && dumpsLeft > 0 && (stuck == 20 || stuck == 60))
        {
            dumpsLeft--;
            const std::string path = dumpDir + "/auto-kein-stand-" + std::to_string(ramFrame) + ".bin";
            std::ofstream f(path, std::ios::binary);
            f.write(reinterpret_cast<const char*>(ramCopy.data()), std::streamsize(ramCopy.size()));
            Log::write((f ? "Diagnose-Dump gespeichert: " : "Diagnose-Dump fehlgeschlagen: ") + path + " – "
                       + locator->lastProblem());
        }
        workPending.store(false, std::memory_order_release);   // Puffer zurück an den Emu-Thread

        // Run mitführen (arbeitet mit dem veröffentlichten Stand, nicht mit dem RAM-Puffer)
        trackRun();
    }
}

void Session::switchGame(const GameModule* to)
{
    workerGame = to;
    workerGameSeen.store(to, std::memory_order_release);
    copySamples = 0;
    copyBatch = 0;
    copyMsSum = 0.0;
    copyMsMax = 0.0;
    // Noch ungespeicherte Kleinigkeiten des bisherigen Runs sichern (Ereignisse sind schon gespeichert)
    if (tracker.dirty())
        tracker.flush();
    locator = to ? std::make_unique<Locator>(*to) : nullptr;
    battles = to ? std::make_unique<BattleWatch>(*to) : nullptr;
    watchedData.reset();
    endedBattle.reset();
    loggedBattle.reset();
    trackedSave.reset();
    recorder.reset();
    {
        std::lock_guard<std::mutex> lock(liveMutex);
        gameData.reset();   // die passenden holt der Worker beim nächsten Lesen
        liveNow = Live{};
        battleNow.reset();
    }
    liveRev.fetch_add(1, std::memory_order_release);
    battleRev.fetch_add(1, std::memory_order_release);
    Log::write(to ? "Spielmodul: " + to->key() + " – suche den Spielstand" : "Spiel wird nicht unterstützt – keine Suche");
}

namespace {
int64_t nowMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}
} // namespace

void Session::trackRun()
{
    std::shared_ptr<const GameData> data;
    std::vector<FateChange> fates;
    {
        std::lock_guard<std::mutex> lock(liveMutex);
        data = gameData;
        fates.swap(fateQueue);
        tracker.setStorageDir(runDir);
    }
    if (!data)
        return;

    const int64_t now = nowMs();
    std::vector<RunLogEntry> entries;
    const LocatorStatus& st = locator->status();
    // Nur der echte Spielstand zählt (gewählte Kopie, Spielzeit läuft, Stand von genau dieser Kopie). Ladepuffer auf dem
    // Titelbild stehen still, sind teils überschrieben und können ältere Boxen haben – daraus kam ein falscher
    // Grundstand (Nicos Tests 03.12.2026: „Gefangen: Elevoltek“ direkt nach dem Laden, siehe Locator::runSave).
    const std::shared_ptr<const LiveSave> save = locator->runSave();
    if (save && save != trackedSave)
    {
        // Neuer bestätigter Stand (oder der erste, seit die Spielzeit läuft) → Abzug → Ereignisse (≈ 0,3 ms)
        trackedSave = save;
        entries = tracker.update(makeSnapshot(readLive(*data, *save)), now, data.get());
    }
    else if (save && st.playTime >= 0)
        entries = tracker.tick(st.playTime, now);   // fehlende Pokémon gelten nach 30 s Spielzeit als weg

    // Kämpfe ins Log; ein beendeter Wildkampf kommt in den Run (nur bei laufender Spielzeit – wie die Ereignisse)
    if (const auto cur = battles->current(); cur && cur != loggedBattle)
    {
        loggedBattle = cur;
        Log::write(describeBattle(*data, *cur));
    }
    bool encountered = false;
    if (endedBattle)
    {
        Log::write(describeBattle(*data, *endedBattle));
        // Nur wenn das Spielmodul weiß, wie der Kampf ausging (S2/W2 noch nicht) – sonst zählte jede Begegnung als verpasst
        if (save && st.ticking && workerGame->knowsBattleResult())
            if (auto e = encounterFromBattle(*data, *endedBattle, now))
                encountered = tracker.encounter(std::move(*e));
        endedBattle.reset();
    }

    const RunState* run = tracker.state();
    if (!run)
        return;
    const bool otherRun = run->fileStem() != publishedRun;
    if (otherRun && (entries.empty() || entries.front().type != "start"))
        Log::write("Run geladen: " + run->name + " (ID " + std::to_string(run->tid) + ") – "
                   + std::to_string(run->mons.size()) + " Pokémon, " + std::to_string(run->countFate(MonFate::Dead)) + " tot");
    for (const RunLogEntry& e : entries)
        Log::write(describeEntry(e, *data));
    bool revived = false;   // ein Tod von Hand zurückgenommen oder markiert
    for (const FateChange& f : fates)
        if (f.dead ? tracker.markDead(f.id, now, f.linkPartner) : tracker.revive(f.id, now, f.reviveFrom))
        {
            revived = true;
            Log::write(describeEntry(run->log.back(), *data));
        }
        else
            Log::write(std::string(f.dead ? "Als tot markieren" : "Tod zurücknehmen") + " ging nicht: " + f.id
                       + " ist im Run unbekannt oder schon " + (f.dead ? "tot/verschwunden" : "lebendig"));

    if (!entries.empty() || revived || encountered || otherRun)
    {
        publishedRun = run->fileStem();
        auto copy = std::make_shared<const RunState>(*run);
        std::lock_guard<std::mutex> lock(liveMutex);
        runNow = std::move(copy);
        runRev.fetch_add(1, std::memory_order_release);
    }
    // Speichern: sofort bei Ereignissen (ein Tod darf nicht verloren gehen), sonst höchstens alle 30 s
    if (tracker.dirty() && (!entries.empty() || revived || encountered || now - lastFlushMs >= 30000))
    {
        if (!tracker.flush())
            Log::write("Run konnte nicht gespeichert werden (Ordner: " + runDir + ")");
        lastFlushMs = now;
    }
}

void Session::setGame(const GameModule* g)
{
    game.store(g, std::memory_order_release);
}

void Session::setDataProvider(DataProvider provider)
{
    std::lock_guard<std::mutex> lock(liveMutex);
    dataProvider = std::move(provider);
}

void Session::setRunDir(const std::string& dir)
{
    std::lock_guard<std::mutex> lock(liveMutex);
    runDir = dir;
}

std::shared_ptr<const LiveBattle> Session::battle() const
{
    std::lock_guard<std::mutex> lock(liveMutex);
    return battleNow;
}

std::shared_ptr<const RunState> Session::run() const
{
    std::lock_guard<std::mutex> lock(liveMutex);
    return runNow;
}

void Session::reviveMon(const std::string& id)
{
    std::lock_guard<std::mutex> lock(liveMutex);
    fateQueue.push_back({id, false, {}, 0});
}

void Session::markDead(const std::string& id)
{
    std::lock_guard<std::mutex> lock(liveMutex);
    fateQueue.push_back({id, true, {}, 0});
}

void Session::soulLinkDeath(const std::string& id, const std::string& partnerKey)
{
    std::lock_guard<std::mutex> lock(liveMutex);
    fateQueue.push_back({id, true, partnerKey, 0});
}

void Session::soulLinkRevive(const std::string& id, int from)
{
    std::lock_guard<std::mutex> lock(liveMutex);
    fateQueue.push_back({id, false, {}, from});
}

Session::Live Session::live() const
{
    std::lock_guard<std::mutex> lock(liveMutex);
    return liveNow;
}

void Session::setDiagnosticsDir(const std::string& dir)
{
    std::lock_guard<std::mutex> lock(liveMutex);
    diagDir = dir;
}

std::future<std::vector<uint8_t>> Session::requestRamCopy()
{
    std::lock_guard<std::mutex> lock(copyMutex);
    copyPromise = std::promise<std::vector<uint8_t>>();
    std::future<std::vector<uint8_t>> result = copyPromise.get_future();
    copyRequested.store(true, std::memory_order_release);
    return result;
}

} // namespace nuzlocke
