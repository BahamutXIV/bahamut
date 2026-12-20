#pragma once

#include "data/datasets/mob_pools/dataset.h"
#include "lua/lua_host.h"
#include "mob/mob_behavior.h"

#include <memory>
#include <string>

namespace bahamut::map
{

struct MobBehaviorLoadResult
{
    std::shared_ptr<const MobBehaviorCatalog> catalog;
    // Names the first malformed field; empty when the catalog decoded.
    std::string error;
};

// Decodes bahamut.mobBehaviors once from the startup state. Nothing is executed
// and no native fallback rows exist: an absent declaration yields the empty
// catalog and a malformed one yields no catalog.
[[nodiscard]] MobBehaviorLoadResult ReadMobBehaviorCatalog(lua::LuaHost& host);

// Compares every behavior cohort with its pool row (class, job and lists).
[[nodiscard]] std::string ValidateMobBehaviorPools(
    const MobBehaviorCatalog&            catalog,
    const data::pools::Dataset::Records& pools);

// Startup check: the declarations decode and agree with the loaded pools.
[[nodiscard]] lua::LuaHostStatus ValidateMobBehaviors(
    lua::LuaHost&                        host,
    const data::pools::Dataset::Records& pools);

} // namespace bahamut::map
