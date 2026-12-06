// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/log.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <deque>
#include <fstream>
#include <mutex>

namespace nuzlocke {

namespace {

constexpr size_t kMaxLines = 2000;

// Ein Mutex schützt die Liste: Emu-Thread und UI-Thread greifen gleichzeitig zu.
std::mutex g_mutex;
std::deque<LogLine> g_lines;
uint64_t g_next = 0;
std::ofstream g_file;   // optional, siehe setFile()
Log::Echo g_echo = nullptr;   // optional, siehe setEcho()

int64_t nowUnixMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

// "HH:MM:SS" in Ortszeit – nur unter g_mutex aufrufen (std::localtime ist nicht threadsicher)
std::string timeOfDay(int64_t unixMs)
{
    const std::time_t t = static_cast<std::time_t>(unixMs / 1000);
    const std::tm* tm = std::localtime(&t);
    char buf[16] = "??:??:??";
    if (tm)
        std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", tm->tm_hour, tm->tm_min, tm->tm_sec);
    return buf;
}

} // namespace

void Log::setFile(const std::string& path)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open())
        g_file.close();
    if (!path.empty())
        g_file.open(path, std::ios::out | std::ios::trunc);
}

void Log::setEcho(Echo echo)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_echo = echo;
}

void Log::write(const std::string& text)
{
    LogLine line{0, nowUnixMs(), text};

    std::lock_guard<std::mutex> lock(g_mutex);   // gibt den Mutex am Blockende automatisch frei
    line.index = g_next++;
    // Log-Zeilen sind selten (Ereignisse, keine Zeile pro Frame) – Schreiben in die Datei kostet daher nichts Spürbares
    if (g_file.is_open())
        g_file << timeOfDay(line.unixMs) << "  " << line.text << std::endl;
    if (g_echo)
        g_echo(line.text);
    g_lines.push_back(std::move(line));
    if (g_lines.size() > kMaxLines)
        g_lines.pop_front();
}

std::vector<LogLine> Log::since(uint64_t from)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    std::vector<LogLine> out;
    for (const LogLine& line : g_lines)
    {
        if (line.index >= from)
            out.push_back(line);
    }
    return out;
}

} // namespace nuzlocke
