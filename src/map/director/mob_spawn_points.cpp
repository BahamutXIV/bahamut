#include "mob_spawn_points.h"

#include "actor/actor_event_conditions_json.h"
#include "actor/script/script_actor_lookup.h"
#include "mob/mob_state.h"

#include <algorithm>
#include <initializer_list>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace bahamut::map
{

std::unordered_map<std::uint32_t, std::string> ResolveBattleNpcContentAreaNames(
    std::span<const ZonePrivateArea> privateAreas)
{
    std::unordered_map<std::uint32_t, std::string> contentAreaNameByZoneId;
    for (const ZonePrivateArea& privateArea : privateAreas)
    {
        if (privateArea.classPath == kBattleNpcSpawnContentAreaClassPath)
        {
            contentAreaNameByZoneId.emplace(privateArea.parentZoneId, privateArea.privateAreaName);
        }
    }

    return contentAreaNameByZoneId;
}

const MapContentBattleSpawnPoint* FindBattleSpawnPointByBattleNpcId(
    const std::span<const MapContentBattleSpawnPoint> catalog,
    const std::uint32_t                               battleNpcId) noexcept
{
    const auto found = std::find_if(
        catalog.begin(),
        catalog.end(),
        [battleNpcId](const MapContentBattleSpawnPoint& spawnPoint)
        {
            return spawnPoint.battleNpcId == battleNpcId;
        });

    return found == catalog.end() ? nullptr : &*found;
}

MobSpawnPoints::MobSpawnPoints(
    std::vector<MapContentBattleSpawnPoint> spawnPoints)
: spawnPoints_(std::move(spawnPoints))
{
}

std::span<const MapContentBattleSpawnPoint> MobSpawnPoints::SpawnPoints() const noexcept
{
    return spawnPoints_;
}

std::size_t MobSpawnPoints::Size() const noexcept
{
    return spawnPoints_.size();
}

const MapContentBattleSpawnPoint* MobSpawnPoints::FindByBattleNpcId(
    const std::uint32_t battleNpcId) const noexcept
{
    return FindBattleSpawnPointByBattleNpcId(spawnPoints_, battleNpcId);
}

const MapContentBattleSpawnPoint* MobSpawnPoints::Find(
    const std::uint32_t    zoneId,
    const std::string_view contentAreaName,
    const std::uint32_t    battleNpcId) const noexcept
{
    const MapContentBattleSpawnPoint* spawnPoint = FindByBattleNpcId(battleNpcId);
    if (spawnPoint == nullptr || spawnPoint->zoneId != zoneId || spawnPoint->contentAreaName != contentAreaName)
    {
        return nullptr;
    }

    return spawnPoint;
}

bool MobSpawnPointsResult::Succeeded() const
{
    return error == MobSpawnPointsError::None && dbStatus.Succeeded();
}

MobSpawnPointsResult QueryMobSpawnPoints::GetMobSpawnPoints(
    std::span<const ZonePrivateArea> privateAreas)
{
    try
    {
        const auto           contentAreas = ResolveBattleNpcContentAreaNames(privateAreas);
        MobSpawnPointsResult result;
        for (const auto& zone : population_.zones)
        {
            for (const auto& [name, definition] : zone.templates)
            {
                if (!definition.authoredDrops.empty() && !definition.loot)
                {
                    throw std::runtime_error("unknown loot in template " + name);
                }
            }
            for (const auto& location : zone.spawns)
            {
                const auto& definition = zone.templates.at(location.templateName);
                const auto& attributes = definition.attributes;
                if (attributes.isAmbient)
                {
                    continue;
                }
                const auto&                pool       = population_.pools.at(definition.pool);
                const auto&                actorClass = population_.actorClasses.at(pool.actorClassId);
                MapContentBattleSpawnPoint spawnPoint;
                spawnPoint.loot            = definition.loot;
                spawnPoint.modifiers       = data::EffectiveModifiers(pool, location);
                spawnPoint.battleNpcId     = location.id;
                spawnPoint.memberNumber    = location.member;
                spawnPoint.uniqueId        = location.uniqueId;
                spawnPoint.position        = location.position;
                spawnPoint.zoneId          = zone.zoneId;
                spawnPoint.contentAreaName = attributes.privateAreaName;
                if (spawnPoint.contentAreaName.empty())
                {
                    if (const auto area = contentAreas.find(zone.zoneId); area != contentAreas.end())
                    {
                        spawnPoint.contentAreaName = area->second;
                    }
                }
                spawnPoint.battleNpcPoolId        = pool.id;
                spawnPoint.level                  = location.minLevel;
                spawnPoint.maxLevel               = location.maxLevel;
                spawnPoint.hp                     = attributes.hp;
                spawnPoint.mp                     = attributes.mp;
                spawnPoint.allegiance             = attributes.allegiance;
                spawnPoint.noExperience           = attributes.noExperience;
                spawnPoint.isHostile              = pool.isHostile && attributes.allegiance != kPlayerTargetingAllegiance;
                spawnPoint.skillListId            = pool.skillListId;
                spawnPoint.spellListId            = pool.spellListId;
                spawnPoint.spellId                = attributes.spellId;
                spawnPoint.spellDamage            = attributes.spellDamage;
                spawnPoint.spellRange             = static_cast<float>(attributes.spellRange);
                spawnPoint.castMs                 = attributes.castMs;
                spawnPoint.recastMs               = attributes.recastMs;
                spawnPoint.castType               = attributes.castType;
                spawnPoint.isCaster               = attributes.spellId != 0 || pool.spellListId != 0;
                spawnPoint.actorClassId           = pool.actorClassId;
                spawnPoint.currentJob             = pool.currentJob;
                spawnPoint.mobRaceId              = pool.mobRaceId.value_or(0);
                spawnPoint.combatDelayMs          = pool.combatDelay;
                spawnPoint.combatDamageMultiplier = pool.combatDmgMult;
                spawnPoint.poolOverrides          = { pool.hpOverride, pool.mpOverride, pool.strengthOverride, pool.vitalityOverride, pool.dexterityOverride, pool.intelligenceOverride, pool.mindOverride, pool.pietyOverride, pool.attackOverride, pool.accuracyOverride, pool.defenseOverride, pool.evasionOverride };
                spawnPoint.classPath              = data::ResolveClassPath(pool, actorClass);
                spawnPoint.displayNameId          = actorClass.displayNameId;
                spawnPoint.propertyFlags          = actorClass.propertyFlags;
                spawnPoint.poolIsNotorious        = pool.isNotorious || HasNotoriousActorClassMarker(spawnPoint.classPath);
                spawnPoint.detectionType          = pool.detectionType;
                spawnPoint.detectionRange         = pool.detectionRange;
                spawnPoint.poolHpPerMille         = pool.hpPerMille;
                spawnPoint.poolPotencial          = pool.potencial;
                spawnPoint.placementHpOverride    = location.hpOverride;
                spawnPoint.placementMpOverride    = location.mpOverride;
                if (!actorClass.eventConditions.empty())
                {
                    spawnPoint.eventConditions = ParseActorEventConditions(actorClass.eventConditions);
                }
                if (!ResolveMobSpawnParameters(spawnPoint.level, spawnPoint.poolOverrides, spawnPoint.placementHpOverride, spawnPoint.placementMpOverride, spawnPoint.hp, spawnPoint.mp, false, spawnPoint.poolIsNotorious, spawnPoint.currentJob, spawnPoint.mobRaceId, spawnPoint.spellListId))
                {
                    throw std::runtime_error("invalid growth inputs for spawn " + std::to_string(location.id));
                }
                result.spawnPoints.push_back(std::move(spawnPoint));
            }
        }
        std::sort(result.spawnPoints.begin(), result.spawnPoints.end(), [](const auto& left, const auto& right)
                  {
                      return left.battleNpcId < right.battleNpcId;
                  });
        return result;
    }
    catch (const std::exception& error)
    {
        return { MobSpawnPointsError::InvalidRow, { db::DbError::QueryFailed, error.what() }, {} };
    }
}

} // namespace bahamut::map
