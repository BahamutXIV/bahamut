#pragma once

#include "actor/script/script_actor_spawn.h"
#include "data/datasets/mob_pools/dataset.h"
#include "mob/mob_state.h"
#include "utils/mobutils.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::map::data::mobs
{

struct LootDefinition;

}

namespace bahamut::map
{

// Provisional open-world home radius until evidence supports finer tuning.
inline constexpr double kDefaultAmbientMobRoamRadius = 10.0;

struct AmbientMobSpawn
{
    // Source identity from mob_spawn_locations; actor ids are a
    // presentation concern and must not replace this key.
    std::uint32_t bnpcId = 0;
    std::uint32_t poolId = 0;
    // The visible spawn and ticked AI share this definition's actor id.
    ScriptActorSpawnDefinition spawn; // visibility: actorId, classId, zoneId, pos, appearance, battleKind
    std::uint16_t              level              = 1;
    std::uint16_t              maxLevel           = 1;
    std::uint32_t              respawnTimeSeconds = 0;
    std::uint8_t               spawnStartHour     = 0;
    std::uint8_t               spawnEndHour       = 0;
    std::uint16_t              spawnWeather       = 0;
    // Minimum-level preview; live spawns resolve their selected level and context.
    MobParameters                parameters;
    MobStatOverrides             poolOverrides;
    std::uint32_t                placementHpOverride    = 0;
    std::uint32_t                placementMpOverride    = 0;
    std::uint32_t                groupHpOverride        = 0;
    std::uint32_t                groupMpOverride        = 0;
    std::uint32_t                skillListId            = 0;
    std::uint32_t                spellListId            = 0;
    std::uint32_t                mobRaceId              = 0;
    std::uint64_t                combatDelayMs          = 0;
    double                       combatDamageMultiplier = 1.0;
    bool                         isCaster               = false;
    bool                         noExperience           = false;
    bool                         isNotorious            = false;
    bool                         isHostile              = true;
    std::optional<std::uint32_t> allegiance;
    std::uint16_t                detectionRangeYalms = 0;
    MobBehaviorFlags             behaviorFlags       = MobBehaviorFlags::None;
    // Empty means this placement retains normal independent-spawn behavior.
    std::string   sharedSlotKey;
    std::string   linkGroup;
    bool          roams                  = true;
    bool          despawnOnConditionLoss = true;
    std::string   privateAreaName;
    std::uint32_t privateAreaLevel = 0;
    // Runtime-only identity for a private ambient actor. Zero denotes the
    // authored/public definition; live content instances receive their own
    // actor id and slot state.
    std::uint64_t contentInstanceId = 0;
    // Nonzero limits engagement to members of this content group, as for Behest targets.
    std::uint64_t engageContentGroupId = 0;
    // Multiplies the resolved maximum HP at spawn.
    double                                            hpScale    = 1.0;
    std::uint32_t                                     currentJob = 0;
    std::shared_ptr<const data::mobs::LootDefinition> loot;
    // Pool rows overridden by the placement's own; applied when the mob spawns.
    std::vector<data::pools::Modifier> modifiers;
};

[[nodiscard]] inline std::string BuildAmbientMobSlotKey(
    const AmbientMobSpawn& spawn)
{
    if (spawn.sharedSlotKey.empty())
    {
        return {};
    }
    const std::string instance = spawn.contentInstanceId == 0
                                     ? std::string{}
                                     : std::to_string(spawn.contentInstanceId) + ':';
    return std::to_string(spawn.spawn.zoneId) + ':' + instance +
           spawn.privateAreaName + ':' + std::to_string(spawn.privateAreaLevel) +
           ':' + spawn.sharedSlotKey;
}

inline constexpr std::uint32_t kAmbientMobActorNumberBase = 3000U;

// The two-digit base-62 instantiate name cannot encode actor numbers at or above this cap.
inline constexpr std::uint32_t kAmbientMobActorNumberCap = 3844U;

} // namespace bahamut::map
