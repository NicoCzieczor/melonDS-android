// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
// Kämpfe im RAM erkennen – siehe battle.h.

#include "nuzlocke/core/battle.h"

#include <algorithm>

#include "nuzlocke/core/game_module.h"
#include "nuzlocke/core/locator.h"

namespace nuzlocke {

namespace {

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

bool BattleWatch::update(const uint8_t* ram, size_t size, const std::vector<PartyCopy>& parties)
{
    justEnded.reset();
    // Kein Kampf und gleiche Team-Strukturen wie beim letzten Lesen (Lage, Anzahl, erstes Pokémon) → es kann keiner
    // begonnen haben (der Beginn bringt das Gegner-Team mit) → nicht suchen. Spart die ≈ 2 ms außerhalb von Kämpfen.
    uint64_t sig = 1469598103934665603ull;
    for (const PartyCopy& p : parties)
        for (uint64_t v : {uint64_t(p.offset), uint64_t(p.count), p.mons[0].key, uint64_t(p.mons[0].valid)})
            sig = (sig ^ v) * 1099511628211ull;
    // Während eines Kampfs oder einer vorbereiteten Struktur (ORAS Angeln) immer suchen
    if (haveSig && sig == lastSig && !cur && !pending && !waiting)
        return false;
    haveSig = true;
    lastSig = sig;
    const std::vector<BattleCandidate> cands = game->findBattles(ram, size, parties);
    const BattleCandidate* act = nullptr;
    for (const BattleCandidate& c : cands)
        if (c.active && (!act || (cur && c.battle.address == cur->address && c.battle.firstKey == cur->firstKey)))
            act = &c;
    auto sameAs = [](const LiveBattle& a, const LiveBattle& b) { return a.address == b.address && a.firstKey == b.firstKey; };

    bool changed = false;
    if (cur)
    {
        if (act && sameAs(act->battle, *cur))
        {
            missed = 0;
            // S2/W2: das Ergebnis steht schon im laufenden Kampf – das letzte eindeutige gilt (ein Sieg ist z. B. nur
            // zu sehen, solange die Gegner-KP noch da sind)
            if (act->rawResult & 7)
                activeResult = act->rawResult & 7;
        }
        else
        {
            // Rest der Struktur mit Ergebnis? Dann ist der Kampf sicher vorbei, sonst erst nach END_AFTER Lesevorgängen.
            // Ohne Rest gilt das Ergebnis, das im laufenden Kampf zu sehen war (S2/W2).
            // Das Ergebnis aus dem laufenden Kampf beendet ihn nicht sofort – ein einzelner Lesevorgang ohne Struktur
            // (halb verschlüsseltes Team) hieße sonst zweimal derselbe Kampf.
            // ORAS: der Rest hat keine Team-Zeiger mehr (firstKey 0) – dann zählt nur die Stelle. Ein neuer Kampf an
            // derselben Stelle wäre wieder „laufend“, kein Rest.
            int rest = battle::Unknown;
            for (const BattleCandidate& c : cands)
                if ((sameAs(c.battle, *cur) || (!c.active && !c.battle.firstKey && c.battle.address == cur->address))
                    && (c.rawResult & 7))
                    rest = c.rawResult & 7;
            if (rest != battle::Unknown || ++missed >= END_AFTER || (act && act->canStart && !sameAs(act->battle, *cur)))
            {
                auto done = std::make_shared<LiveBattle>(*cur);
                done->ended = true;
                done->result = rest != battle::Unknown ? rest : activeResult;
                justEnded = std::move(done);
                cur.reset();
                missed = 0;
                changed = true;
            }
        }
    }
    if (!cur)
    {
        // Ein neuer Kampf gilt erst, wenn er zweimal in Folge wirklich läuft (canStart, z. B. mit BattleMons in ORAS)
        if (act && act->canStart)
        {
            waiting = false;
            if (pending && sameAs(act->battle, *pending))
            {
                cur = std::make_shared<const LiveBattle>(act->battle);
                pending.reset();
                missed = 0;
                activeResult = act->rawResult & 7;
                changed = true;
            }
            else
                pending = std::make_shared<const LiveBattle>(act->battle);
        }
        else
        {
            pending.reset();
            waiting = act != nullptr;
        }
    }
    return changed;
}

} // namespace nuzlocke
