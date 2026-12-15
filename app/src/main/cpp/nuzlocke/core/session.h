// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
//
// Das Modul für eine Emulator-Instanz. Kein Qt, kein melonDS: bekommt nur den Main-RAM als Bytes.
//
// Threads:
//  - onFrame() läuft im Emu-Thread direkt nach RunFrame(). Dann steht die emulierte CPU und der RAM ist
//    in sich konsistent. Hier nur kurze Arbeit – nie UI, Dateien oder Netzwerk (das Spiel würde ruckeln).
//    Alle READ_EVERY Frames kopiert er den Main-RAM (4 MB, deutlich unter 1 ms) für den Hintergrund-Thread.
//  - Hintergrund-Thread („Worker“, startet beim ersten Frame): sucht darin den Spielstand (Locator) und legt jeden
//    neuen bestätigten Stand als unveränderlichen Schnappschuss ab. Wie, weiß das Spielmodul (game_module.h), das die
//    Oberfläche beim Laden einer ROM setzt (setGame). Ohne Modul (Spiel nicht unterstützt) sucht er nicht.
//  - live()/liveRevision()/requestRamCopy() dürfen aus jedem Thread kommen (z. B. aus der Oberfläche).

#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "nuzlocke/core/battle.h"
#include "nuzlocke/core/locator.h"
#include "nuzlocke/core/recorder.h"
#include "nuzlocke/core/run_state.h"

namespace nuzlocke {

class GameData;
class GameModule;

class Session
{
public:
    ~Session();

    // Beendet den Hintergrund-Thread sauber und sichert den Run-Stand (idempotent, auch im Destruktor).
    // Sinnvoll vor Programmende (z. B. aboutToQuit), damit kein Worker mehr läuft, wenn statische Objekte abgebaut werden.
    void stop();

    // Emu-Thread, nach jedem RunFrame(). ram = Main-RAM, mask = MainRAMMask (Größe − 1, beim DS 0x3FFFFF = 4 MB).
    void onFrame(const uint8_t* ram, uint32_t mask);

    // Emu-Thread, wenn der Spielspeicher auf mehrere Bereiche verteilt liegt (3DS-Heap). copy(dst) schreibt genau
    // size Byte nach dst und wird nur aufgerufen, wenn wirklich gelesen wird (alle READ_EVERY Frames bei freiem
    // Worker, oder bei requestRamCopy). Sonst nur atomare Prüfungen (< 1 µs). size == 0 = noch kein Speicher.
    void onFrameCopy(size_t size, const std::function<void(uint8_t* dst)>& copy);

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
    // Forschung (Entwickler → Mitschnitt, recorder.h): Kampf-Struktur und Skript-Flags ins Log, Dumps in den Ordner
    // von setDiagnosticsDir. Aus jedem Thread; aus = Standard.
    void setRecording(bool on) { recording.store(on, std::memory_order_relaxed); }
    bool isRecording() const { return recording.load(std::memory_order_relaxed); }

    // Laufendes Spiel (moduleForCode zum Spielcode der ROM; nullptr = nicht unterstützt → keine Suche). Billig, darf
    // aus jedem Thread kommen, auch aus dem Emu-Thread. Beim Wechsel fängt der Worker neu an (Suche, Kampf, Daten).
    void setGame(const GameModule* game);

    // Run-Zustand (run_state.h): Der Worker führt ihn bei jedem neuen Stand mit – auch wenn keine Oberfläche offen ist.
    // Einmal beim Start setzen: woher die Spieldaten eines Spiels kommen (Originaldaten; für Box-Level, Story-Marker und
    // lesbare Log-Zeilen – unveränderlich, der Worker liest sie) und der Ordner für die Run-Dateien.
    // Die Funktion ruft der Worker beim Spielwechsel auf (nie der Emu-Thread) – sie darf etwas laden, muss aber
    // threadsicher sein. nullptr = (noch) keine Daten, der Worker fragt beim nächsten Lesen wieder.
    using DataProvider = std::function<std::shared_ptr<const GameData>(const GameModule&)>;
    void setDataProvider(DataProvider provider);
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
    void handleFrame(size_t size, bool measureCopy, const char* ramLabel,
                     void (*copy)(const void*, uint8_t*, size_t), const void* ctx);
    void workerLoop();
    void switchGame(const GameModule* to);   // Worker: anderes Spiel → Suche, Kampf, Daten neu
    void trackRun();   // Worker: neuer Stand → Run-Zustand, Log, Speichern

    std::atomic<uint64_t> frames{0};
    bool loggedStart = false;                  // nur im Emu-Thread
    std::atomic<bool> copyRequested{false};   // schnell prüfbar in jedem Frame, ohne Mutex
    std::atomic<const GameModule*> game{nullptr};   // setGame
    std::atomic<const GameModule*> workerGameSeen{nullptr};   // vom Worker aktualisiert (vermeidet Kopien ohne Spiel)
    std::mutex copyMutex;                      // schützt copyPromise
    std::promise<std::vector<uint8_t>> copyPromise;

    // Übergabe Emu-Thread → Worker. ramCopy gehört abwechselnd einem von beiden:
    // workPending == false → Emu-Thread darf füllen; true → Worker liest, Emu-Thread fasst ihn nicht an.
    std::thread worker;
    std::mutex workMutex;                      // schützt stopWorker und das Aufwecken
    std::condition_variable workCv;
    bool stopWorker = false;
    std::atomic<bool> stopped{false};
    std::atomic<bool> workPending{false};
    std::vector<uint8_t> ramCopy;
    uint64_t ramFrame = 0;
    double ramCopyMs = -1.0;                   // Kopierdauer im Emu-Thread (< 0 = nicht gemessen)
    uint64_t copySamples = 0;                  // nur im Worker: Statistik für die Heap-Kopierdauer
    uint64_t copyBatch = 0;
    double copyMsSum = 0.0;
    double copyMsMax = 0.0;
    const GameModule* workerGame = nullptr;    // nur im Worker: Spiel, für das locator/battles gebaut sind
    std::unique_ptr<Locator> locator;          // nur im Worker; nullptr = kein unterstütztes Spiel
    std::unique_ptr<BattleWatch> battles;      // nur im Worker
    std::shared_ptr<const LiveBattle> endedBattle;   // nur im Worker: in diesem Lesevorgang beendeter Kampf
    std::shared_ptr<const LiveBattle> loggedBattle;  // nur im Worker: zuletzt ins Log geschriebener laufender Kampf
    std::shared_ptr<const GameData> watchedData;   // nur im Worker: Daten, deren Story-Marker der Locator beobachtet

    mutable std::mutex liveMutex;              // schützt liveNow, diagDir, gameData, dataProvider, runDir, fateQueue, runNow
    Live liveNow;
    std::atomic<uint64_t> liveRev{0};
    std::string diagDir;
    int dumpsLeft = 4;                         // nur im Worker
    std::atomic<bool> recording{false};
    bool recorderOn = false;                   // nur im Worker
    Recorder recorder;                         // nur im Worker

    std::shared_ptr<const GameData> gameData;  // Daten zum Spiel des Workers (vom dataProvider)
    DataProvider dataProvider;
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
