// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0
// Spielmodul Omega Rubin / Alpha Saphir – siehe game_oras.h.

#include "nuzlocke/core/game_oras.h"
#include "nuzlocke/core/pk4.h"
#include "nuzlocke/core/save_oras.h"

#include <cctype>
#include <cstdio>

namespace nuzlocke {

std::string oras::titleCode(unsigned long long titleId)
{
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016llX", titleId);
    return buf;
}

namespace {

using namespace oras;

bool sameCode(const std::string& code, const char* title)
{
    if (code.size() != 16)
        return false;
    for (size_t i = 0; i < 16; i++)
        if (std::toupper(static_cast<unsigned char>(code[i])) != title[i])
            return false;
    return true;
}

class OrasModule final : public GameModule
{
public:
    std::string key() const override { return "oras"; }
    std::string dataFile() const override { return "oras-original.json"; }
    bool handles(const std::string& gameCode) const override
    {
        return sameCode(gameCode, TITLE_OR) || sameCode(gameCode, TITLE_AS);
    }

    // --- RAM: kommt in Phase 4 ---
    std::vector<PartyCopy> findParties(const uint8_t*, size_t) const override { return {}; }
    std::vector<SaveCandidate> saveBlocksFrom(const std::vector<PartyCopy>&, const uint8_t*, size_t) const override
    {
        return {};
    }
    std::string explainSaveBlock(const uint8_t*, size_t, size_t) const override
    {
        return "ORAS: Spielstand im RAM noch nicht erforscht (Phase 4)";
    }
    bool cutSave(const uint8_t*, size_t, const SaveCandidate&, std::vector<uint8_t>&,
                 std::vector<uint8_t>&) const override
    {
        return false;
    }

    // --- Spielstand (Datei-Layout, save_oras.h) ---
    size_t partyOffset() const override { return PARTY; }
    size_t partyMonSize() const override { return PK6_PARTY_SIZE; }
    void putPartyMon(const uint8_t* decrypted, int slot, std::vector<uint8_t>& general) const override
    {
        const size_t at = PARTY + size_t(slot) * PK6_PARTY_SIZE;
        if (slot >= 0 && slot < 6 && at + PK6_PARTY_SIZE <= general.size())
            encryptPk6(decrypted, PK6_PARTY_SIZE, general.data() + at);
    }
    bool mergesBattleParties() const override { return false; }
    std::vector<BattleMonStats> battleMonStats(const uint8_t*, size_t, const std::vector<PartyCopy>&,
                                               const SaveCandidate&) const override
    {
        return {};
    }

    SaveRegions saveRegions(const uint8_t* s, const uint8_t* storage, const std::vector<size_t>& watch) const override
    {
        (void)storage;
        SaveRegions r;
        // Trainer (MyStatus) und Geld/Orden; die Spielzeit steht in einem eigenen Block und bleibt draußen
        uint64_t trainer = fingerprint(s + TRAINER, 0x170);
        trainer = fingerprint(s + MONEY, 5, trainer);
        r.add(SaveRegions::Trainer, 0, trainer);
        r.add(SaveRegions::PartyHead, 0, fingerprint(s + PARTY_COUNT, 1));
        for (int i = 0; i < 6; i++)
            r.add(SaveRegions::Party, i, fingerprint(s + PARTY + size_t(i) * PK6_PARTY_SIZE, PK6_PARTY_SIZE));
        r.add(SaveRegions::Daycare, 0, fingerprint(s + DAYCARE, 0x3E0));
        for (int b = 0; b < BOX_COUNT; b++)
            r.add(SaveRegions::Box, b,
                  fingerprint(s + BOXES + size_t(b) * BOX_SLOTS * PK6_BOX_SIZE, size_t(BOX_SLOTS) * PK6_BOX_SIZE));
        r.add(SaveRegions::StorageRest, 0, fingerprint(s + BOX_LAYOUT, 0x440));
        uint64_t watched = FINGERPRINT_START;
        for (size_t o : watch)
            if (o < SAVE_SIZE)
                watched = fingerprint(s + o, 1, watched);
        r.add(SaveRegions::Watched, 0, watched);
        return r;
    }
    std::vector<size_t> watchedBytes(const GameData&) const override
    {
        return {PLAYER_ZONE, PLAYER_ZONE + 1};   // Ortswechsel sofort sehen; Story-Marker kommen in Phase 9
    }

    SaveContents readSave(const GameData& d, const uint8_t* general, const uint8_t*) const override
    {
        return readSaveORAS(d, general);
    }

    // --- Kämpfe: Phase 4 ---
    std::vector<BattleCandidate> findBattles(const uint8_t*, size_t, const std::vector<PartyCopy>&) const override
    {
        return {};
    }
    bool knowsBattleResult() const override { return false; }

    int starterMetLocation() const override { return 204; }   // Route 101, Lv 5 (wie Hub hub-save.js starterMet)
};

} // namespace

const GameModule& orasModule()
{
    static const OrasModule module;
    return module;
}

} // namespace nuzlocke
