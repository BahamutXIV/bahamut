#include "mob/ambient_mobs.h"

#include "actor/actor_event_conditions_json.h"
#include "actor/script/script_actor_init_params.h"
#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actor_spawn.h"
#include "mob/mob_parts.h"
#include "mob/mob_state.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace bahamut::map
{
namespace
{

[[nodiscard]] bool isCasterJob(std::uint32_t currentJob)
{
    return currentJob == kAmbientMobCasterJobThaumaturge || currentJob == kAmbientMobCasterJobConjurer;
}

[[nodiscard]] std::optional<AmbientMobSpawn> buildSpawn(
    const AmbientMobRow&                                          row,
    const std::unordered_map<std::uint32_t, CharacterAppearance>& appearanceByClassId,
    const std::string&                                            zoneName,
    const std::uint32_t                                           actorNumber)
{
    AmbientMobSpawn spawn;
    spawn.loot                      = row.loot;
    spawn.bnpcId                    = row.bnpcId;
    spawn.poolId                    = row.poolId;
    ScriptActorSpawnDefinition& def = spawn.spawn;
    def.actorId                     = MakeNpcActorId(row.zoneId, actorNumber);
    def.actorNumber                 = actorNumber;
    def.actorClassId                = row.actorClassId;
    def.level                       = row.level;
    def.propertyFlags               = row.propertyFlags;
    def.battleKind                  = (row.allegiance == kPlayerTargetingAllegiance)
                                          ? ScriptActorBattleKind::AllyBattleNpc
                                          : ScriptActorBattleKind::HostileBattleNpc;
    def.uniqueId                    = row.runtimeUniqueId.empty()
                                          ? BuildAmbientMobUniqueId(row.scriptName, row.bnpcId)
                                          : row.runtimeUniqueId;
    def.zoneId                      = row.zoneId;
    def.zoneName                    = zoneName;
    def.classPath                   = BuildScriptActorClientClassPath(row.classPath);
    // The client's 0x00cc decoder runs away without a class name and a
    // terminated init-param span, so both must be filled like script actors.
    def.className = BuildScriptActorClassName(def.classPath);
    // Hostile mobs expose their race's breakable parts; an allied battle NPC
    // keeps the opening-NPC role, whose first part flag marks an active target.
    const bool allied     = def.battleKind == ScriptActorBattleKind::AllyBattleNpc;
    def.partsExistsMask   = allied ? PartMaskBit(MobPart::Body) : PartsForRace(row.mobRaceId);
    def.encodedInitParams = BuildScriptActorInitParams(
        def.classPath,
        def.actorClassId,
        allied ? BuildOpeningNpcInitReturnParams(true)
               : BuildBattleNpcInitReturnParams(
                     def.partsExistsMask,
                     HasMobBehaviorFlag(row.behaviorFlags, MobBehaviorFlags::Aggressive)));
    def.position      = row.position;
    def.displayNameId = row.displayNameId;
    if (!row.customDisplayName.empty())
    {
        def.customDisplayName = row.customDisplayName;
    }

    if (!row.eventConditionsJson.empty())
    {
        def.eventConditions = ParseActorEventConditions(row.eventConditionsJson);
    }

    const auto appearance = appearanceByClassId.find(row.actorClassId);
    if (appearance != appearanceByClassId.end())
    {
        def.appearance = appearance->second;
    }

    spawn.level                                   = row.level;
    spawn.maxLevel                                = row.maxLevel;
    spawn.respawnTimeSeconds                      = row.respawnTimeSeconds;
    spawn.spawnStartHour                          = row.spawnStartHour;
    spawn.spawnEndHour                            = row.spawnEndHour;
    spawn.spawnWeather                            = row.spawnWeather;
    spawn.behaviorFlags                           = row.behaviorFlags;
    const bool                         notorious  = HasNotoriousActorClassMarker(row.classPath) || row.isNotorious;
    const std::optional<MobParameters> parameters = ResolveMobSpawnParameters(
        row.level,
        row.poolOverrides,
        row.placementHpOverride,
        row.placementMpOverride,
        row.hp,
        row.mp,
        false,
        notorious,
        row.currentJob,
        row.mobRaceId,
        row.spellListId);
    if (!parameters.has_value())
    {
        return std::nullopt;
    }
    spawn.parameters             = *parameters;
    spawn.poolOverrides          = row.poolOverrides;
    spawn.placementHpOverride    = row.placementHpOverride;
    spawn.placementMpOverride    = row.placementMpOverride;
    spawn.groupHpOverride        = row.hp;
    spawn.groupMpOverride        = row.mp;
    spawn.noExperience           = row.noExperience;
    spawn.modifiers              = row.modifiers;
    spawn.isNotorious            = notorious;
    spawn.isHostile              = row.isHostile && row.allegiance != kPlayerTargetingAllegiance;
    spawn.allegiance             = row.allegiance;
    spawn.detectionRangeYalms    = row.detectionRange;
    spawn.spawn.hpPerMille       = row.hpPerMille;
    spawn.skillListId            = row.skillListId;
    spawn.spellListId            = row.spellListId;
    spawn.mobRaceId              = row.mobRaceId;
    spawn.combatDelayMs          = row.combatDelayMs;
    spawn.combatDamageMultiplier = row.combatDamageMultiplier;
    spawn.isCaster               = isCasterJob(row.currentJob) || row.spellListId != 0U;
    spawn.currentJob             = row.currentJob;
    spawn.privateAreaName        = row.privateAreaName;
    spawn.privateAreaLevel       = row.privateAreaLevel;
    spawn.sharedSlotKey          = row.sharedSlotKey;
    spawn.linkGroup              = row.linkGroup;
    spawn.roams                  = row.roams;
    spawn.despawnOnConditionLoss = row.despawnOnConditionLoss;
    spawn.spawn.isPrivateArea    = !row.privateAreaName.empty();
    spawn.spawn.privateAreaName  = row.privateAreaName;
    spawn.spawn.privateAreaLevel = row.privateAreaLevel;
    return spawn;
}

// The pool's share of a row. The caller sets allegiance first, which hostility reads.
void applyPool(
    AmbientMobRow&           parsed,
    const data::pools::Pool& pool,
    const data::ActorClass&  actorClass,
    const std::string&       classPath)
{
    parsed.poolId                 = pool.id;
    parsed.actorClassId           = pool.actorClassId;
    parsed.currentJob             = pool.currentJob;
    parsed.mobRaceId              = pool.mobRaceId.value_or(0);
    parsed.combatDelayMs          = pool.combatDelay;
    parsed.combatDamageMultiplier = pool.combatDmgMult;
    parsed.behaviorFlags          = static_cast<MobBehaviorFlags>(pool.aggroType);
    parsed.skillListId            = pool.skillListId;
    parsed.spellListId            = pool.spellListId;
    parsed.poolOverrides          = { pool.hpOverride, pool.mpOverride, pool.strengthOverride, pool.vitalityOverride, pool.dexterityOverride, pool.intelligenceOverride, pool.mindOverride, pool.pietyOverride, pool.attackOverride, pool.accuracyOverride, pool.defenseOverride, pool.evasionOverride };
    parsed.isHostile              = pool.isHostile && parsed.allegiance != kPlayerTargetingAllegiance;
    parsed.isNotorious            = pool.isNotorious;
    parsed.detectionType          = pool.detectionType;
    parsed.detectionRange         = pool.detectionRange;
    parsed.hpPerMille             = pool.hpPerMille;
    if (parsed.isHostile && pool.detectionRange != 0)
    {
        const auto senses = pool.detectionType == 0 ? 1 : pool.detectionType;
        auto       flags  = MobBehaviorFlags::Aggressive;
        if ((senses & 1) != 0)
        {
            flags = flags | MobBehaviorFlags::Sight;
        }
        if ((senses & 2) != 0)
        {
            flags = flags | MobBehaviorFlags::Scent;
        }
        if ((senses & 4) != 0)
        {
            flags = flags | MobBehaviorFlags::Sound;
        }
        if ((senses & 8) != 0)
        {
            flags = flags | MobBehaviorFlags::LowHp;
        }
        if ((senses & 0x20) != 0)
        {
            flags = flags | MobBehaviorFlags::Magic;
        }
        parsed.behaviorFlags = flags;
    }
    parsed.classPath           = classPath;
    parsed.propertyFlags       = actorClass.propertyFlags;
    parsed.displayNameId       = actorClass.displayNameId;
    parsed.eventConditionsJson = actorClass.eventConditions;
}

} // namespace

bool AmbientMobsResult::Succeeded() const
{
    return error == AmbientMobsError::None && dbStatus.Succeeded();
}

std::string BuildAmbientMobUniqueId(std::string_view scriptName, std::uint32_t bnpcId)
{
    const std::string_view name =
        scriptName.empty() ? std::string_view("ambient_monster") : scriptName;
    return std::string(name) + '_' + std::to_string(bnpcId);
}

std::vector<AmbientMobSpawn> BuildAmbientMobSpawns(
    const std::vector<AmbientMobRow>&                             rows,
    const std::unordered_map<std::uint32_t, CharacterAppearance>& appearanceByClassId,
    const ZoneRegistry&                                           zoneRegistry)
{
    std::vector<AmbientMobSpawn> spawns;
    spawns.reserve(rows.size());

    std::unordered_map<std::uint32_t, std::uint32_t> nextIndexByZone;

    for (const AmbientMobRow& row : rows)
    {
        const ZoneDefinition* zone = zoneRegistry.GetZone(row.zoneId);
        if (zone == nullptr)
        {
            continue;
        }

        const std::uint32_t zoneIndex   = nextIndexByZone[row.zoneId];
        const std::uint32_t actorNumber = kAmbientMobActorNumberBase + zoneIndex;
        if (actorNumber >= kAmbientMobActorNumberCap)
        {
            continue;
        }
        nextIndexByZone[row.zoneId] = zoneIndex + 1;

        std::optional<AmbientMobSpawn> spawn = buildSpawn(row, appearanceByClassId, zone->zoneName, actorNumber);
        if (!spawn.has_value())
        {
            continue;
        }
        spawns.push_back(std::move(*spawn));
    }

    return spawns;
}

AmbientMobsResult QueryAmbientMobs::GetAmbientMobRows()
{
    try
    {
        AmbientMobsResult result;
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
                if (!attributes.isAmbient)
                {
                    continue;
                }
                const auto& pool       = population_.pools.at(definition.pool);
                const auto& actorClass = population_.actorClasses.at(pool.actorClassId);
                const auto  classPath  = data::ResolveClassPath(pool, actorClass);
                if (classPath.empty())
                {
                    continue;
                }
                AmbientMobRow parsed;
                parsed.loot               = definition.loot;
                parsed.modifiers          = data::EffectiveModifiers(pool, location);
                parsed.bnpcId             = location.id;
                parsed.runtimeUniqueId    = location.uniqueId;
                parsed.position           = location.position;
                parsed.customDisplayName  = location.customDisplayName;
                parsed.zoneId             = zone.zoneId;
                parsed.privateAreaName    = attributes.privateAreaName;
                parsed.privateAreaLevel   = attributes.privateAreaLevel;
                parsed.sharedSlotKey      = location.slotKey;
                parsed.level              = location.minLevel;
                parsed.maxLevel           = location.maxLevel;
                parsed.respawnTimeSeconds = attributes.respawnTime;
                parsed.spawnStartHour     = attributes.spawnStartHour;
                parsed.spawnEndHour       = attributes.spawnEndHour;
                parsed.spawnWeather       = attributes.spawnWeather;
                parsed.hp                 = attributes.hp;
                parsed.mp                 = attributes.mp;
                parsed.allegiance         = attributes.allegiance;
                parsed.noExperience       = attributes.noExperience;
                parsed.scriptName         = location.script;
                applyPool(parsed, pool, actorClass, classPath);
                parsed.placementHpOverride    = location.hpOverride;
                parsed.placementMpOverride    = location.mpOverride;
                parsed.linkGroup              = location.linkGroup;
                parsed.roams                  = location.roams;
                parsed.despawnOnConditionLoss = attributes.despawnOnConditionLoss;
                if (!ResolveMobSpawnParameters(parsed.level, parsed.poolOverrides, parsed.placementHpOverride, parsed.placementMpOverride, parsed.hp, parsed.mp, false, parsed.isNotorious, parsed.currentJob, parsed.mobRaceId, parsed.spellListId))
                {
                    throw std::runtime_error("invalid growth inputs for spawn " + std::to_string(location.id));
                }
                result.rows.push_back(std::move(parsed));
            }
        }
        std::sort(result.rows.begin(), result.rows.end(), [](const auto& left, const auto& right)
                  {
                      return left.bnpcId < right.bnpcId;
                  });
        return result;
    }
    catch (const std::exception& error)
    {
        return { AmbientMobsError::InvalidRow, { db::DbError::QueryFailed, error.what() }, {} };
    }
}

AmbientMobsResult QueryAmbientMobs::GetSpeciesRows()
{
    try
    {
        std::vector<const data::pools::Pool*> ordered;
        for (const auto& [name, pool] : population_.pools)
        {
            static_cast<void>(name);
            ordered.push_back(&pool);
        }
        std::sort(ordered.begin(), ordered.end(), [](const auto* left, const auto* right)
                  {
                      return left->id < right->id;
                  });
        AmbientMobsResult                 result;
        std::unordered_set<std::uint32_t> classes;
        for (const auto* pool : ordered)
        {
            const auto actorClass = population_.actorClasses.find(pool->actorClassId);
            if (actorClass == population_.actorClasses.end() || classes.contains(pool->actorClassId))
            {
                continue;
            }
            const auto classPath = data::ResolveClassPath(*pool, actorClass->second);
            if (classPath.empty())
            {
                continue;
            }
            AmbientMobRow parsed;
            parsed.modifiers = pool->modifiers;
            applyPool(parsed, *pool, actorClass->second, classPath);
            if (!ResolveMobSpawnParameters(parsed.level, parsed.poolOverrides, 0, 0, 0, 0, false, parsed.isNotorious, parsed.currentJob, parsed.mobRaceId, parsed.spellListId))
            {
                continue;
            }
            classes.insert(pool->actorClassId);
            result.rows.push_back(std::move(parsed));
        }
        return result;
    }
    catch (const std::exception& error)
    {
        return { AmbientMobsError::InvalidRow, { db::DbError::QueryFailed, error.what() }, {} };
    }
}

std::unordered_map<std::uint32_t, AmbientMobSpawn> BuildMobSpeciesTemplates(
    const std::vector<AmbientMobRow>&                             rows,
    const std::unordered_map<std::uint32_t, CharacterAppearance>& appearanceByClassId)
{
    std::unordered_map<std::uint32_t, AmbientMobSpawn> templates;
    for (const AmbientMobRow& row : rows)
    {
        std::optional<AmbientMobSpawn> spawn = buildSpawn(row, appearanceByClassId, std::string(), 0);
        if (spawn.has_value())
        {
            templates.try_emplace(row.actorClassId, std::move(*spawn));
        }
    }
    return templates;
}

} // namespace bahamut::map
