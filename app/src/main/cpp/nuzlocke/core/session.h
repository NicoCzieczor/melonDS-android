// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Das Modul für eine Emulator-Instanz. Kein Qt, kein melonDS: bekommt nur den Main-RAM als Bytes.
//
// Threads:
//  - onFrame() läuft im Emu-Thread direkt nach RunFrame(). Dann steht die emulierte CPU und der RAM ist
//    in sich konsistent. Hier nur kurze Arbeit – nie UI, Dateien oder Netzwerk (das Spiel würde ruckeln).
//    Alle READ_EVERY Frames kopiert er den Main-RAM (4 MB, deutlich unter 1 ms) für den Hintergrund-Thread.
//  - Hintergrund-Thread („Worker“, startet beim ersten Frame): sucht darin den Spielstand (Locator) und legt jeden
//    neuen bestätigten Stand als unveränderlichen Schnappschuss ab.
//  - live()/liveRevision()/requestRamCopy() dürfen aus jedem Thread kommen (z. B. aus der Oberfläche).

#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "nuzlocke/core/battle.h"
#include "nuzlocke/core/locator.h"
#include "nuzlocke/core/run_state.h"

namespace nuzlocke {

class GameData;

class Session
{
public:
    ~Session();

    // Emu-Thread, nach jedem RunFrame(). ram = Main-RAM, mask = MainRAMMask (Größe − 1, beim DS 0x3FFFFF = 4 MB).
    void onFrame(const uint8_t* ram, uint32_t mask);

    // Kopie des Main-RAM beim nächsten Frame anfordern. Das Ergebnis kommt über die „future“
    // (wie CompletableFuture in Java): Der Emu-Thread füllt sie, der Aufrufer wartet mit wait_for()/get().
    // Eine neue Anforderung ersetzt eine noch offene alte (deren future meldet dann broken_promise).
    std::future<std::vector<uint8_t>> requestRamCopy();

    uint64_t frameCount() const { return frames.load(std::memory_order_relaxed); }

    // Live-Spielstand. Die Revision steigt bei jedem neuen Stand und bei jedem Statuswechsel – billig abzufragen
    // (z. B. alle 250 ms per Timer); nur wenn sie sich geändert hat, live() holen.
    struct Live
    {
        LocatorStatus status;
        std::shared_ptr<const LiveSave> save;   // nullptr = noch nie gefunden
    };
    uint64_t liveRevision() const { return liveRev.load(std::memory_order_acquire); }
    Live live() const;

    // Fehlersuche: Hängt der Live-Stand ≈ 5 s bzw. 15 s, speichert der Worker die RAM-Kopie in diesen Ordner
    // (auto-kein-stand-<Frame>.bin, höchstens 4 pro Programmstart). Leer = aus.
    void setDiagnosticsDir(const std::string& dir);

    // Run-Zustand (run_state.h): Der Worker führt ihn bei jedem neuen Stand mit – auch wenn keine Oberfläche offen ist.
    // Vor dem ersten Spiel setzen: Spieldaten (nur für Box-Level und lesbare Log-Zeilen; unveränderlich, darf aus dem
    // Worker gelesen werden) und Ordner für die Run-Dateien.
    void setGameData(std::shared_ptr<const GameData> data);
    void setRunDir(const std::string& dir);
    // Aktueller Run als unveränderlicher Schnappschuss (nullptr = noch keiner); Revision steigt bei jeder Änderung
    uint64_t runRevision() const { return runRev.load(std::memory_order_acquire); }
    std::shared_ptr<const RunState> run() const;
    // Tod von Hand zurücknehmen bzw. von Hand als tot markieren (aus jedem Thread; der Worker erledigt es beim
    // nächsten Lesen, in der Reihenfolge der Aufrufe)
    void reviveMon(const std::string& id);
    void markDead(const std::string& id);
    // Soul Link (Nico, 08.12.2026: „Tod = Tod“): stirbt mit, weil der Partner partnerKey gestorben ist – bzw. lebt
    // wieder (from 2 = der Partner lebt wieder, 3 = der Partner hat den Tod im Duo zurückgenommen). Gleiche
    // Warteschlange wie oben.
    void soulLinkDeath(const std::string& id, const std::string& partnerKey);
    void soulLinkRevive(const std::string& id, int from = 2);

    // Laufender Kampf (battle.h), nullptr = keiner. Revision steigt bei Beginn und Ende.
    uint64_t battleRevision() const { return battleRev.load(std::memory_order_acquire); }
    std::shared_ptr<const LiveBattle> battle() const;

    static constexpr uint64_t READ_EVERY = 15;   // Frames zwischen zwei Lesevorgängen (≈ 0,25 s)

private:
    void workerLoop();
    void trackRun();   // Worker: neuer Stand → Run-Zustand, Log, Speichern

    std::atomic<uint64_t> frames{0};
    std::atomic<bool> copyRequested{false};   // schnell prüfbar in jedem Frame, ohne Mutex
    std::mutex copyMutex;                      // schützt copyPromise
    std::promise<std::vector<uint8_t>> copyPromise;

    // Übergabe Emu-Thread → Worker. ramCopy gehört abwechselnd einem von beiden:
    // workPending == false → Emu-Thread darf füllen; true → Worker liest, Emu-Thread fasst ihn nicht an.
    std::thread worker;
    std::mutex workMutex;                      // schützt stopWorker und das Aufwecken
    std::condition_variable workCv;
    bool stopWorker = false;
    std::atomic<bool> workPending{false};
    std::vector<uint8_t> ramCopy;
    uint64_t ramFrame = 0;
    Locator locator;                           // nur im Worker benutzt
    BattleWatch battles;                       // nur im Worker
    std::shared_ptr<const LiveBattle> endedBattle;   // nur im Worker: in diesem Lesevorgang beendeter Kampf
    std::shared_ptr<const LiveBattle> loggedBattle;  // nur im Worker: zuletzt ins Log geschriebener laufender Kampf
    std::shared_ptr<const GameData> watchedData;   // nur im Worker: Daten, deren Story-Marker der Locator beobachtet

    mutable std::mutex liveMutex;              // schützt liveNow, diagDir, gameData, runDir, fateQueue, runNow
    Live liveNow;
    std::atomic<uint64_t> liveRev{0};
    std::string diagDir;
    int dumpsLeft = 4;                         // nur im Worker

    std::shared_ptr<const GameData> gameData;
    std::string runDir;
    struct FateChange
    {
        std::string id;
        bool dead = false;                     // true = tot markieren, false = zurücknehmen
        std::string linkPartner;               // tot: Soul Link wegen dieses Partners ("" = von Hand)
        int reviveFrom = 0;                    // zurücknehmen: RunLogEntry::from (0 von Hand, 2 Soul Link, 3 Duo)
    };
    std::vector<FateChange> fateQueue;
    std::shared_ptr<const RunState> runNow;
    std::shared_ptr<const LiveBattle> battleNow;   // unter liveMutex
    std::atomic<uint64_t> battleRev{0};
    std::atomic<uint64_t> runRev{0};
    RunTracker tracker;                        // nur im Worker (nach dem Ende des Workers: Destruktor)
    std::string publishedRun;                  // nur im Worker: Datei-Name des zuletzt veröffentlichten Runs
    int64_t lastFlushMs = 0;                   // nur im Worker
    std::shared_ptr<const LiveSave> trackedSave;   // nur im Worker: zuletzt an den Run gegebener Stand
};

} // namespace nuzlocke
