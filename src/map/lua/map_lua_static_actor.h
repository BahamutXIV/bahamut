#pragma once

#include "actor/character_state.h"

#include <cstdint>
#include <string>

namespace bahamut::map
{

struct MapLuaStaticActorEntry
{
    std::uint32_t actorId = 0;
    std::string   actorName;
    std::uint32_t actorClassId = 0;
    std::string   classPath;
    std::string   className;
    bool          isCommand = false;
    std::string   privateAreaName;
    std::uint32_t privateAreaLevel = 0;
    bool          isQuest          = false;
    // Script actor spawns carry their authored position into the Lua handle
    // resolver so movement intents can preserve x/y/z while changing facing.
    bool              hasPosition = false;
    CharacterPosition position;
    // Runtime registration, distinct from the reusable actor/class ids.
    std::uint64_t sourceIdentity           = 0;
    bool          isOpenWorldCoffer        = false;
    std::uint32_t openWorldCofferKeyItemId = 0;
};

} // namespace bahamut::map
