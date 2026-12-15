// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
// Mitschnitt für die Forschung – siehe recorder.h.

#include "nuzlocke/core/recorder.h"

#include <cstdio>
#include <cstring>
#include <fstream>

#include "nuzlocke/core/game_data.h"
#include "nuzlocke/core/log.h"

namespace nuzlocke {

namespace {

constexpr int FOLLOW_READS = 40;         // nach dem Kampf ≈ 10 s schauen, ob ein Gegner im Spielstand auftaucht
constexpr int QUIET_AFTER = 20;          // ändert sich eine Variable/ein Flag öfter, wird es still
constexpr int MAX_ITEMS = 60;            // höchstens so viele Änderungen je Log-Zeile

std::string keyText(uint64_t key)
{
    char buf[40];
    std::snprintf(buf, sizeof buf, "%x-%u-%u", unsigned(key >> 32), unsigned((key >> 16) & 0xFFFF), unsigned(key & 0xFFFF));
    return buf;
}

std::string seconds(uint64_t frames)
{
    char buf[24];
    std::snprintf(buf, sizeof buf, "%.1f s", double(frames) / 60.0);
    return buf;
}

// Wo steht das Pokémon im Spielstand? "" = nirgends
std::string whereIs(const SaveContents& c, const std::string& key)
{
    for (size_t i = 0; i < c.party.size(); i++)
        if (c.party[i].key() == key)
            return "Team Platz " + std::to_string(i + 1);
    for (size_t b = 0; b < c.boxes.size(); b++)
        for (size_t s = 0; s < c.boxes[b].mons.size(); s++)
            if (c.boxes[b].mons[s] && c.boxes[b].mons[s]->key() == key)
                return "Box " + std::to_string(b + 1) + " Platz " + std::to_string(s + 1);
    return "";
}

} // namespace

void Recorder::reset()
{
    last = BattleTrace{};
    follow.clear();
    followReads = 0;
    story.clear();
    changes.clear();
}

void Recorder::dump(const uint8_t* ram, size_t size, uint64_t frame, const std::string& dir, const std::string& what)
{
    if (dir.empty() || dumpsLeft <= 0)
        return;
    dumpsLeft--;
    char name[96];
    std::snprintf(name, sizeof name, "/auto-kampf-%02d-%s-%llu.bin", battleNo, what.c_str(), (unsigned long long)frame);
    const std::string path = dir + name;
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(ram), std::streamsize(size));
    Log::write(std::string(f ? "Mitschnitt: Dump " : "Mitschnitt: Dump fehlgeschlagen: ") + path
               + (dumpsLeft == 0 ? " (das war der letzte für diesen Start)" : ""));
}

void Recorder::update(const GameModule& game, const GameData* data, const uint8_t* ram, size_t size,
                      const std::vector<PartyCopy>& parties, const LiveSave* save, uint64_t frame,
                      const std::string& dumpDir)
{
    const BattleTrace t = game.battleTrace(ram, size, parties, data);
    if (t.text != last.text || t.present != last.present)
    {
        const std::string nr = std::to_string(battleNo + (t.present && !last.present ? 1 : 0));
        if (t.present && !last.present)
        {
            battleNo++;
            resultDumped = false;
            follow.clear();
            followReads = 0;
            Log::write("Mitschnitt: Kampf " + nr + " beginnt – " + t.text);
            dump(ram, size, frame, dumpDir, "start");
        }
        else if (!t.present && last.present)
        {
            Log::write("Mitschnitt: Kampf " + nr + " – BattleSetup weg" + (t.text.empty() ? "" : " – jetzt: " + t.text));
            dump(ram, size, frame, dumpDir, "weg");
            follow = last.foes;
            followReads = FOLLOW_READS;
            goneFrame = frame;
        }
        else
            Log::write("Mitschnitt: " + (t.text.empty() ? std::string("(keine Kampf-Struktur)") : t.text));
        if (t.present && last.present && t.result != last.result && !resultDumped)
        {
            resultDumped = true;
            dump(ram, size, frame, dumpDir, "ergebnis" + std::to_string(t.result));
        }
        last = t;
    }

    // Nach dem Kampf: taucht ein Gegner im Spielstand auf (gefangen)?
    if (followReads > 0 && save && data)
    {
        followReads--;
        const SaveContents c = readLive(*data, *save);
        for (auto it = follow.begin(); it != follow.end();)
        {
            const std::string where = whereIs(c, keyText(*it));
            if (where.empty())
            {
                ++it;
                continue;
            }
            Log::write("Mitschnitt: Gegner " + keyText(*it) + " jetzt im Spielstand (" + where + "), "
                       + seconds(frame - goneFrame) + " nach dem Kampf");
            it = follow.erase(it);
        }
        if (follow.empty())
            followReads = 0;
        else if (followReads == 0)
        {
            for (uint64_t k : follow)
                Log::write("Mitschnitt: Gegner " + keyText(k) + " nicht im Spielstand (" + seconds(frame - goneFrame)
                           + " nach dem Kampf)");
            follow.clear();
        }
    }

    traceStory(game, ram, size, save);
}

void Recorder::traceStory(const GameModule& game, const uint8_t* ram, size_t size, const LiveSave* save)
{
    const StoryLayout l = game.storyLayout();
    if (!l.varCount || !save || save->address < game.ramBase())
    {
        story.clear();
        return;
    }
    const size_t base = size_t(save->address - game.ramBase());
    const size_t varBytes = size_t(l.varCount) * 2, flagBytes = (size_t(l.flagCount) + 7) / 8;
    if (base + l.vars + varBytes > size || base + l.flags + flagBytes > size)
        return;
    std::vector<uint8_t> now(varBytes + flagBytes);
    std::memcpy(now.data(), ram + base + l.vars, varBytes);
    std::memcpy(now.data() + varBytes, ram + base + l.flags, flagBytes);
    if (story.empty() || storyAt != base)
    {
        char buf[120];
        std::snprintf(buf, sizeof buf, "Mitschnitt: Skript-Speicher bei 0x%08X – %d Variablen, %d Flags",
                      unsigned(save->address + l.vars), l.varCount, l.flagCount);
        Log::write(buf);
        story = std::move(now);
        storyAt = base;
        return;
    }
    if (now == story)
        return;
    std::string text;
    int items = 0, more = 0;
    auto add = [&](int id, const std::string& item) {
        const int n = ++changes[id];
        if (n > QUIET_AFTER)
            return;
        if (items >= MAX_ITEMS)
        {
            more++;
            return;
        }
        items++;
        text += " " + item + (n == QUIET_AFTER ? " (ändert sich ständig – ab jetzt still)" : "");
    };
    char buf[64];
    for (int i = 0; i < l.varCount; i++)
    {
        const int o = now[size_t(i) * 2] | (now[size_t(i) * 2 + 1] << 8);
        const int p = story[size_t(i) * 2] | (story[size_t(i) * 2 + 1] << 8);
        if (o == p)
            continue;
        std::snprintf(buf, sizeof buf, "V0x%04X %d→%d", l.varFirst + i, p, o);
        add(l.varFirst + i, buf);
    }
    for (int n = 0; n < l.flagCount; n++)
    {
        const size_t byte = varBytes + size_t(n) / 8;
        const bool on = (now[byte] >> (n % 8)) & 1, was = (story[byte] >> (n % 8)) & 1;
        if (on == was)
            continue;
        std::snprintf(buf, sizeof buf, "%sF0x%03X", on ? "+" : "−", n);
        add(-1 - n, buf);
    }
    story = std::move(now);
    if (more)
        text += " … (+" + std::to_string(more) + " weitere)";
    if (!text.empty())
        Log::write("Mitschnitt: Skript" + text);
}

} // namespace nuzlocke
