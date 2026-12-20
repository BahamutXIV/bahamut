#pragma once

#include "data/loader.h"
#include "db/database.h"
#include "mob/ambient_mob_spawn.h"
#include "zone/zone_registry.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

inline constexpr std::uint32_t kAmbientMobCasterJobThaumaturge = 22;
inline constexpr std::uint32_t kAmbientMobCasterJobConjurer    = 23;

struct AmbientMobRow
{
    std::uint32_t                                     bnpcId = 0;
    std::uint32_t                                     poolId = 0;
    std::string                                       runtimeUniqueId;
    CharacterPosition                                 position;
    std::string                                       customDisplayName;
    std::uint32_t                                     zoneId = 0;
    std::string                                       privateAreaName;
    std::uint32_t                                     privateAreaLevel = 0;
    std::string                                       sharedSlotKey;
    std::uint16_t                                     level              = 1;
    std::uint16_t                                     maxLevel           = 1;
    std::uint32_t                                     respawnTimeSeconds = 0;
    std::uint8_t                                      spawnStartHour     = 0;
    std::uint8_t                                      spawnEndHour       = 0;
    std::uint16_t                                     spawnWeather       = 0;
    std::uint32_t                                     hp                 = 0;
    std::uint32_t                                     mp                 = 0;
    std::uint32_t                                     allegiance         = 0;
    std::string                                       scriptName;
    std::uint32_t                                     actorClassId           = 0;
    std::uint32_t                                     currentJob             = 0;
    std::uint32_t                                     mobRaceId              = 0;
    std::uint64_t                                     combatDelayMs          = 0;
    double                                            combatDamageMultiplier = 1.0;
    MobBehaviorFlags                                  behaviorFlags          = MobBehaviorFlags::None;
    std::uint32_t                                     skillListId            = 0;
    std::uint32_t                                     spellListId            = 0;
    MobStatOverrides                                  poolOverrides;
    bool                                              isHostile           = true;
    bool                                              noExperience        = false;
    bool                                              isNotorious         = false;
    bool                                              hpPerMille          = false;
    std::uint8_t                                      detectionType       = 0;
    std::uint16_t                                     detectionRange      = 0;
    std::uint32_t                                     placementHpOverride = 0;
    std::uint32_t                                     placementMpOverride = 0;
    std::string                                       linkGroup;
    bool                                              roams                  = true;
    bool                                              despawnOnConditionLoss = true;
    std::string                                       classPath;
    std::uint32_t                                     propertyFlags = 0;
    std::uint32_t                                     displayNameId = 0xFFFFFFFFU;
    std::string                                       eventConditionsJson;
    std::shared_ptr<const data::mobs::LootDefinition> loot;
    std::vector<data::pools::Modifier>                modifiers;
};

// The group script name plus the per-spawn bnpc id is the stable runtime
// identity quest ENpc lookups match on.
[[nodiscard]] std::string BuildAmbientMobUniqueId(
    std::string_view scriptName,
    std::uint32_t    bnpcId);

enum class AmbientMobsError
{
    None,
    InvalidRow
};

struct AmbientMobsResult
{
    AmbientMobsError           error = AmbientMobsError::None;
    db::DbStatus               dbStatus;
    std::vector<AmbientMobRow> rows;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] std::vector<AmbientMobSpawn> BuildAmbientMobSpawns(
    const std::vector<AmbientMobRow>&                             rows,
    const std::unordered_map<std::uint32_t, CharacterAppearance>& appearanceByClassId,
    const ZoneRegistry&                                           zoneRegistry);

// One placement-free template per actor class, keyed by class, for content that
// spawns a species at points of its own.
[[nodiscard]] std::unordered_map<std::uint32_t, AmbientMobSpawn> BuildMobSpeciesTemplates(
    const std::vector<AmbientMobRow>&                             rows,
    const std::unordered_map<std::uint32_t, CharacterAppearance>& appearanceByClassId);

class QueryAmbientMobs
{
public:
    explicit QueryAmbientMobs(const data::Population& population)
    : population_(population)
    {
    }

    [[nodiscard]] AmbientMobsResult GetAmbientMobRows();
    // One row per actor class from its lowest-id pool, without zone or placement.
    [[nodiscard]] AmbientMobsResult GetSpeciesRows();

private:
    const data::Population& population_;
};

} // namespace bahamut::map
