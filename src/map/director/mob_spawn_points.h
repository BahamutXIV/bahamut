#pragma once

#include "actor/actor_event_conditions.h"
#include "actor/character_state.h"
#include "actor/script/script_actor_lookup.h"
#include "data/datasets/mob_pools/dataset.h"
#include "data/loader.h"
#include "db/database.h"
#include "utils/mobutils.h"
#include "zone/zone_private_area.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bahamut::map::data::mobs
{

struct LootDefinition;

}

namespace bahamut::map
{

struct MapContentBattleSpawnPoint
{
    std::uint32_t        zoneId = 0;
    std::string          contentAreaName;
    std::uint32_t        battleNpcId     = 0;
    std::uint32_t        battleNpcPoolId = 0;
    std::uint32_t        actorClassId    = 0;
    std::uint32_t        mobRaceId       = 0;
    std::string          uniqueId;
    CharacterPosition    position;
    bool                 isHostile              = false;
    std::uint32_t        hp                     = 0;
    std::uint64_t        combatDelayMs          = 0;
    double               combatDamageMultiplier = 1.0;
    bool                 isCaster               = false;
    std::uint32_t        skillListId            = 0U;
    std::uint32_t        spellListId            = 0U;
    std::uint16_t        spellId                = 0U;
    std::uint16_t        spellDamage            = 0U;
    double               spellRange             = 0.0;
    std::uint64_t        castMs                 = 0U;
    std::uint64_t        recastMs               = 0U;
    std::uint8_t         castType               = 0U;
    std::uint16_t        level                  = 1U;
    std::uint16_t        maxLevel               = 1U;
    std::uint32_t        mp                     = 0U;
    MobStatOverrides     poolOverrides;
    bool                 poolIsNotorious = false;
    bool                 poolHpPerMille  = false;
    std::optional<float> poolPotencial;
    std::uint8_t         detectionType       = 0;
    std::uint16_t        detectionRange      = 0;
    std::uint32_t        placementHpOverride = 0;
    std::uint32_t        placementMpOverride = 0;
    // Empty falls back to isHostile.
    std::optional<std::uint32_t>                      allegiance;
    std::uint32_t                                     currentJob   = 0;
    bool                                              noExperience = false;
    std::shared_ptr<const data::mobs::LootDefinition> loot;
    // Pool rows overridden by the placement's own; applied when the mob spawns.
    std::vector<data::pools::Modifier> modifiers;
    // Set when the placement names its member; otherwise the spawn id's zone-local part.
    std::optional<std::uint32_t> memberNumber;
    // The actor class row, so a content area without curated spawn data can
    // still spawn the battle NPC for its entrants.
    std::string                         classPath;
    std::uint32_t                       displayNameId = 0;
    std::uint32_t                       propertyFlags = 0;
    std::optional<ActorEventConditions> eventConditions;
};

[[nodiscard]] inline std::uint32_t ContentBattleNpcMemberNumber(
    const MapContentBattleSpawnPoint& spawnPoint) noexcept
{
    return spawnPoint.memberNumber.value_or(spawnPoint.battleNpcId % kZoneQualifiedMobIdBlockSize);
}

// Linear scan is fine at this size (dozens of rows); shared by
// MobSpawnPoints and callers that only hold a span (e.g. the Lua
// dispatch context, which defaults to an empty span for hooks that never
// touch battle NPC spawning).
[[nodiscard]] const MapContentBattleSpawnPoint* FindBattleSpawnPointByBattleNpcId(
    std::span<const MapContentBattleSpawnPoint> catalog,
    std::uint32_t                               battleNpcId) noexcept;

// Hydrated from zone-owned scripted rows at map startup.
class MobSpawnPoints
{
public:
    MobSpawnPoints() = default;
    explicit MobSpawnPoints(std::vector<MapContentBattleSpawnPoint> spawnPoints);

    [[nodiscard]] std::span<const MapContentBattleSpawnPoint> SpawnPoints() const noexcept;
    [[nodiscard]] std::size_t                                 Size() const noexcept;

    [[nodiscard]] const MapContentBattleSpawnPoint* FindByBattleNpcId(
        std::uint32_t battleNpcId) const noexcept;

    [[nodiscard]] const MapContentBattleSpawnPoint* Find(
        std::uint32_t    zoneId,
        std::string_view contentAreaName,
        std::uint32_t    battleNpcId) const noexcept;

private:
    std::vector<MapContentBattleSpawnPoint> spawnPoints_;
};

// The runtime keys content areas by this CreateContentArea class (see
// sql/zone_private_areas.sql); a zone can carry other private-area
// classes too, but only this one is a battle NPC spawn's content area.
inline constexpr std::string_view kBattleNpcSpawnContentAreaClassPath =
    "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";

// Resolve content-area names from hydrated rows; tests use the same mapping.
[[nodiscard]] std::unordered_map<std::uint32_t, std::string> ResolveBattleNpcContentAreaNames(
    std::span<const ZonePrivateArea> privateAreas);

enum class MobSpawnPointsError
{
    None,
    InvalidRow
};

struct MobSpawnPointsResult
{
    MobSpawnPointsError                     error = MobSpawnPointsError::None;
    db::DbStatus                            dbStatus;
    std::vector<MapContentBattleSpawnPoint> spawnPoints;

    [[nodiscard]] bool Succeeded() const;
};

class QueryMobSpawnPoints
{
public:
    explicit QueryMobSpawnPoints(const data::Population& population)
    : population_(population)
    {
    }

    [[nodiscard]] MobSpawnPointsResult GetMobSpawnPoints(
        std::span<const ZonePrivateArea> privateAreas);

private:
    const data::Population& population_;
};

} // namespace bahamut::map
