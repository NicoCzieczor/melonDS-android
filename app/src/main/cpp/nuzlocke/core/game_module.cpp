// PokéHub Emu – Teil des melonDS-Forks, GPL-3.0

#include "nuzlocke/core/game_module.h"
#include "nuzlocke/core/game_b2w2.h"
#include "nuzlocke/core/game_oras.h"
#include "nuzlocke/core/game_platinum.h"

namespace nuzlocke {

const std::vector<const GameModule*>& allModules()
{
    static const std::vector<const GameModule*> modules = {&platinumModule(), &b2w2Module(), &orasModule()};
    return modules;
}

const GameModule* moduleForCode(const std::string& gameCode)
{
    for (const GameModule* m : allModules())
        if (m->handles(gameCode))
            return m;
    return nullptr;
}

const GameModule* moduleByKey(const std::string& key)
{
    for (const GameModule* m : allModules())
        if (m->key() == key)
            return m;
    return nullptr;
}

SaveContents readLive(const GameData& d, const LiveSave& save)
{
    if (!save.game)
        return {};
    return save.game->readSave(d, save.general.data(), save.storage.data());
}

} // namespace nuzlocke
