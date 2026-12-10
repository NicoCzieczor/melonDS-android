// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
// Kämpfe im RAM erkennen – siehe battle.h.

#include "nuzlocke/core/battle.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>

#include "nuzlocke/core/locator.h"

namespace nuzlocke {

namespace {

inline uint32_t u32(const uint8_t* b, size_t o)
{
    return uint32_t(b[o]) | uint32_t(b[o + 1]) << 8 | uint32_t(b[o + 2]) << 16 | uint32_t(b[o + 3]) << 24;
}

// So viele Lesevorgänge in Folge ohne den laufenden Kampf, bis er als beendet gilt, falls die Struktur kein Ergebnis
// zeigt (≈ 1 s): Beim Lesen mitten in einem Frame ist ein Team manchmal halb verschlüsselt und kurz nicht zu finden.
constexpr int END_AFTER = 4;

} // namespace

const char* battle::resultName(int r)
{
    switch (r)
    {
    case Win: return "win";
    case Lose: return "lose";
    case Draw: return "draw";
    case Captured: return "captured";
    case PlayerFled: return "fled";
    case EnemyFled: return "enemyFled";
    default: return "unknown";
    }
}

std::vector<BattleCandidate> findBattles(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties)
{
    using namespace battle;
    std::vector<BattleCandidate> out;
    if (parties.size() < 2 || size < DTO_SIZE)
        return out;
    std::unordered_map<uint32_t, const PartyCopy*> byAddr;
    for (const PartyCopy& p : parties)
        byAddr[MAIN_RAM_BASE + uint32_t(p.offset)] = &p;
    const uint32_t lo = MAIN_RAM_BASE, hi = MAIN_RAM_BASE + uint32_t(size);
    auto partyAt = [&](uint32_t addr) -> const PartyCopy* {
        if (addr < lo || addr >= hi)
            return nullptr;
        auto it = byAddr.find(addr);
        return it == byAddr.end() ? nullptr : it->second;
    };

    for (size_t i = 0; i + DTO_SIZE <= size; i += 4)
    {
        // Schnellprüfung zuerst: Team-Zeiger 0 und 1 zeigen in den RAM
        const uint32_t a = u32(ram, i + DTO_PARTIES), b = u32(ram, i + DTO_PARTIES + 4);
        if (a < lo || a >= hi || b < lo || b >= hi)
            continue;
        const PartyCopy* own = partyAt(a);
        const PartyCopy* enemy = own ? partyAt(b) : nullptr;
        if (!enemy || enemy == own || enemy->count < 1 || !enemy->mons[0].valid)
            continue;
        const uint32_t type = u32(ram, i + DTO_TYPE);
        const uint32_t map = u32(ram, i + DTO_MAP);
        if ((type & ~0x7FFu) || map >= 0x1000)
            continue;

        BattleCandidate c;
        LiveBattle& lb = c.battle;
        lb.address = MAIN_RAM_BASE + uint32_t(i);
        lb.type = type;
        lb.status = u32(ram, i + DTO_STATUS);
        lb.map = int(map);
        const uint32_t label = u32(ram, i + DTO_LABEL);
        lb.label = label < 0x10000 ? int(label) : 0;
        for (size_t t = 0; t < 4; t++)
        {
            const uint32_t id = u32(ram, i + DTO_TRAINERS + 4 * t);
            lb.trainers[t] = id < 0x10000 ? int(id) : 0;
        }
        lb.firstKey = enemy->mons[0].key;
        auto addParty = [&](const PartyCopy& p) {
            for (int k = 0; k < p.count && k < 6; k++)
                if (p.mons[size_t(k)].valid)
                {
                    std::array<uint8_t, PK4_PARTY_SIZE> raw{};
                    std::memcpy(raw.data(), ram + p.offset + 8 + size_t(k) * PK4_PARTY_SIZE, PK4_PARTY_SIZE);
                    lb.enemies.push_back(raw);
                }
        };
        addParty(*enemy);
        if (type & TWO_VS_TWO)
            if (const PartyCopy* second = partyAt(u32(ram, i + DTO_PARTIES + 12)); second && second != enemy && second != own)
                addParty(*second);

        c.rawResult = int(u32(ram, i + DTO_RESULT));
        // Läuft: Ergebnis noch offen (Bits 6/7 = Fluchtversuch zählen nicht) und das Gegner-Team liegt ein zweites
        // Mal im RAM – die Kopie, mit der das Kampfsystem rechnet
        bool copy = false;
        for (const PartyCopy& p : parties)
            copy = copy || (&p != enemy && p.count == enemy->count && p.mons[0].valid && p.mons[0].key == lb.firstKey);
        c.active = (c.rawResult & 0x3F) == 0 && copy;
        out.push_back(std::move(c));
    }
    return out;
}

bool BattleWatch::update(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties)
{
    justEnded.reset();
    // Kein Kampf und gleiche Team-Strukturen wie beim letzten Lesen (Lage, Anzahl, erstes Pokémon) → es kann keiner
    // begonnen haben (der Beginn bringt das Gegner-Team mit) → nicht suchen. Spart die ≈ 2 ms außerhalb von Kämpfen.
    uint64_t sig = 1469598103934665603ull;
    for (const PartyCopy& p : parties)
        for (uint64_t v : {uint64_t(p.offset), uint64_t(p.count), p.mons[0].key, uint64_t(p.mons[0].valid)})
            sig = (sig ^ v) * 1099511628211ull;
    // Während eines Kampfs immer suchen: das Ergebnis steht in der Struktur, bevor die Kopie verschwindet
    if (haveSig && sig == lastSig && !cur && !pending)
        return false;
    haveSig = true;
    lastSig = sig;
    const std::vector<BattleCandidate> cands = findBattles(ram, size, parties);
    const BattleCandidate* act = nullptr;
    for (const BattleCandidate& c : cands)
        if (c.active && (!act || (cur && c.battle.address == cur->address && c.battle.firstKey == cur->firstKey)))
            act = &c;
    auto sameAs = [](const LiveBattle& a, const LiveBattle& b) { return a.address == b.address && a.firstKey == b.firstKey; };

    bool changed = false;
    if (cur)
    {
        if (act && sameAs(act->battle, *cur))
            missed = 0;
        else
        {
            // Rest der Struktur mit Ergebnis? Dann ist der Kampf sicher vorbei, sonst erst nach END_AFTER Lesevorgängen
            int result = battle::Unknown;
            for (const BattleCandidate& c : cands)
                if (sameAs(c.battle, *cur) && (c.rawResult & 7))
                    result = c.rawResult & 7;
            if (result != battle::Unknown || ++missed >= END_AFTER || (act && !sameAs(act->battle, *cur)))
            {
                auto done = std::make_shared<LiveBattle>(*cur);
                done->ended = true;
                done->result = result;
                justEnded = std::move(done);
                cur.reset();
                missed = 0;
                changed = true;
            }
        }
    }
    if (!cur)
    {
        // Ein neuer Kampf gilt erst, wenn er zweimal in Folge gefunden wurde (wie „zweimal gleich“ beim Spielstand)
        if (act && pending && sameAs(act->battle, *pending))
        {
            cur = std::make_shared<const LiveBattle>(act->battle);
            pending.reset();
            missed = 0;
            changed = true;
        }
        else
            pending = act ? std::make_shared<const LiveBattle>(act->battle) : nullptr;
    }
    return changed;
}

} // namespace nuzlocke
