#include "map_runtime.h"

#include "actor/script/script_actor_spawn.h"
#include "battle/body_radius.h"
#include "data/enums/mob_modifier.h"
#include "map_runtime_internal.h"
#include "mob/monster_speeds.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/sub_packet.h"
#include "utils/mobutils.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AmbientMobLifecycleKey;
using runtime_detail::IsHardPrivateContent;
using runtime_detail::kAmbientMobStreamRadiusYalms;
using runtime_detail::RollSourceMobLevel;

const AmbientMobSpawn* MapRuntime::FindAmbientMobDefinitionByActorId(
    const std::uint32_t actorId) const
{
    const auto instance = ambientMobInstanceDefinitions_.find(actorId);
    if (instance != ambientMobInstanceDefinitions_.end())
    {
        return &instance->second;
    }

    const auto authored = ambientMobBnpcIdsByActorId_.find(actorId);
    return authored != ambientMobBnpcIdsByActorId_.end()
               ? &ambientMobDefinitions_.at(authored->second)
               : nullptr;
}

const AmbientMobSpawn* MapRuntime::ResolveAmbientMobDefinitionForSession(
    const std::uint32_t bnpcId,
    const std::uint32_t sessionId)
{
    const auto authored = ambientMobDefinitions_.find(bnpcId);
    if (authored == ambientMobDefinitions_.end())
    {
        return nullptr;
    }
    if (authored->second.privateAreaName.empty())
    {
        return &authored->second;
    }

    const MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return nullptr;
    }
    const std::uint64_t contentInstanceId =
        session->character->currentContentInstanceId;
    const MapContentAreaState* area = FindLiveAmbientContentArea(contentInstanceId);
    if (area == nullptr ||
        session->character->currentZoneId != area->parentZoneId ||
        !session->character->currentPrivateArea.has_value() ||
        *session->character->currentPrivateArea != area->areaName ||
        session->character->currentPrivateAreaType != area->privateAreaType ||
        authored->second.spawn.zoneId != area->parentZoneId ||
        authored->second.privateAreaName != area->areaName ||
        authored->second.privateAreaLevel != area->privateAreaType)
    {
        return nullptr;
    }

    AmbientMobSpawn instance     = MakeAmbientMobInstanceSpawn(authored->second, *area);
    const auto [found, inserted] = ambientMobInstanceDefinitions_.try_emplace(
        instance.spawn.actorId,
        std::move(instance));
    static_cast<void>(inserted);
    return &found->second;
}

const MapContentAreaState* MapRuntime::FindLiveAmbientContentArea(
    const std::uint64_t contentInstanceId) const
{
    if (contentInstanceId == 0)
    {
        return nullptr;
    }

    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        const MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr)
        {
            continue;
        }

        for (const MapContentAreaState& area : session->contentAreas)
        {
            if (ContentInstanceIdOf(area) == contentInstanceId && !area.isFinished)
            {
                return &area;
            }
        }
    }

    return nullptr;
}

AmbientMobSpawn MapRuntime::MakeAmbientMobInstanceSpawn(
    const AmbientMobSpawn&     definition,
    const MapContentAreaState& area) const
{
    AmbientMobSpawn instance         = definition;
    instance.contentInstanceId       = ContentInstanceIdOf(area);
    instance.spawn.contentInstanceId = instance.contentInstanceId;
    instance.spawn.actorId           = MakeContentBattleNpcActorId(
        definition.spawn.zoneId,
        area.instanceSlot,
        definition.bnpcId);
    instance.spawn.actorNumber = kContentActorNumberOffset |
                                 MakeContentInstanceActorNumber(
                                     area.instanceSlot,
                                     definition.bnpcId %
                                         kZoneQualifiedMobIdBlockSize);
    return instance;
}

MapBroadcastScope MapRuntime::AmbientMobBroadcastScope(
    const AmbientMobSpawn& definition) const
{
    if (definition.contentInstanceId == 0)
    {
        if (definition.privateAreaName.empty())
        {
            return PublicBroadcastScope();
        }
        return MapBroadcastScope{ definition.privateAreaName,
                                  definition.privateAreaLevel,
                                  0,
                                  std::nullopt };
    }

    const MapContentAreaState* area =
        FindLiveAmbientContentArea(definition.contentInstanceId);
    if (area == nullptr)
    {
        // An actor whose owner has already torn down is deliberately unroutable.
        return MapBroadcastScope{ definition.privateAreaName,
                                  definition.privateAreaLevel,
                                  definition.contentInstanceId,
                                  std::nullopt };
    }

    if (area->publicEvent)
    {
        return PublicBroadcastScope();
    }
    const MapSession* owner = sessions_.GetSession(area->ownerSessionId);
    return MapBroadcastScope{ definition.privateAreaName,
                              definition.privateAreaLevel,
                              definition.contentInstanceId,
                              owner != nullptr && owner->currentContentGroupId != 0
                                  ? std::optional<std::uint64_t>(owner->currentContentGroupId)
                                  : std::nullopt };
}

std::uint16_t MapRuntime::AmbientMobWeather(const std::uint32_t zoneId) const noexcept
{
    const auto found = zoneWeather_.find(zoneId);
    return found != zoneWeather_.end() ? found->second : ArrivalWeatherId();
}

bool MapRuntime::AmbientMobConditionsEligible(
    const AmbientMobSpawn& definition,
    const std::uint64_t    nowMillis) const noexcept
{
    const AmbientSpawnConditions conditions{
        definition.spawnStartHour,
        definition.spawnEndHour,
        definition.spawnWeather
    };
    return IsAmbientSpawnEligible(
        conditions,
        ToEorzeaTime(nowMillis),
        AmbientMobWeather(definition.spawn.zoneId));
}

void MapRuntime::RemoveAmbientMobSpawn(const std::uint32_t actorId)
{
    ambientMobSpawn_.erase(
        std::remove_if(
            ambientMobSpawn_.begin(),
            ambientMobSpawn_.end(),
            [actorId](const ScriptActorSpawnDefinition& definition)
            {
                return definition.actorId == actorId;
            }),
        ambientMobSpawn_.end());
}

bool MapRuntime::SpawnAmbientMobDefinition(
    const AmbientMobSpawn& definition,
    const std::uint64_t    nowMillis,
    const bool             ignoreConditions)
{
    const std::string slotKey = BuildAmbientMobSlotKey(definition);
    if (!slotKey.empty())
    {
        AmbientMobSlotRuntimeState& slot =
            ambientMobSlotRuntimeStates_[slotKey];
        if (slot.activeBnpcId != 0U &&
            slot.activeBnpcId != AmbientMobLifecycleKey(definition))
        {
            return false;
        }
    }
    if (mobs_.Get(definition.spawn.actorId) != nullptr ||
        (!ignoreConditions && !AmbientMobConditionsEligible(definition, nowMillis)))
    {
        return false;
    }

    const std::uint16_t          selectedLevel = definition.maxLevel > definition.level
                                                     ? RollSourceMobLevel(
                                                           definition.level, definition.maxLevel)
                                                     : definition.level;
    const MapContentAreaState*   area          = FindLiveAmbientContentArea(definition.contentInstanceId);
    std::optional<MobParameters> parameters    = ResolveMobSpawnParameters(
        selectedLevel,
        definition.poolOverrides,
        definition.placementHpOverride,
        definition.placementMpOverride,
        definition.groupHpOverride,
        definition.groupMpOverride,
        area != nullptr && IsHardPrivateContent(*area),
        definition.isNotorious,
        definition.currentJob,
        definition.mobRaceId,
        definition.spellListId);
    if (!parameters.has_value())
    {
        return false;
    }
    if (definition.hpScale != 1.0)
    {
        parameters->hpMax = static_cast<decltype(parameters->hpMax)>(
            std::clamp(std::round(static_cast<double>(parameters->hpMax) * definition.hpScale), 1.0, 65535.0));
    }
    ScriptActorSpawnDefinition actorSpawn = definition.spawn;
    actorSpawn.level                      = selectedLevel;
    actorSpawn.hp                         = parameters->hpMax;
    actorSpawn.hpMax                      = parameters->hpMax;
    actorSpawn.mp                         = parameters->mpMax;
    actorSpawn.mpMax                      = parameters->mpMax;
    ScriptActorSpawnPlan spawnPlan        = BuildScriptActorSpawnAndInitPlan(actorSpawn);
    if (!spawnPlan.Succeeded())
    {
        return false;
    }
    for (const ScriptActorSpawnEntry& entry : spawnPlan.entries)
    {
        if (!entry.packet.has_value())
        {
            return false;
        }
    }

    MobState& mob    = mobs_.GetOrCreate(definition.spawn.actorId);
    mob.actorId      = definition.spawn.actorId;
    mob.classId      = definition.spawn.actorClassId;
    mob.poolId       = definition.poolId;
    mob.battleNpcId  = definition.bnpcId;
    mob.currentJob   = definition.currentJob;
    mob.mobRaceId    = definition.mobRaceId;
    mob.zoneId       = definition.spawn.zoneId;
    mob.position     = definition.spawn.position;
    mob.homePosition = definition.spawn.position;
    mob.bodyRadius   = battle::BodyRadius(definition.spawn.appearance, false);
    mob.roamRadius   = definition.roams
                           ? kDefaultAmbientMobRoamRadius
                           : 0.0;
    {
        const std::uint64_t spawnedAt = CurrentMillisecondsUtc();
        mob.nextRoamMillis            = spawnedAt + MobFirstRoamWaitMs(mob.actorId, spawnedAt);
    }
    ApplyMobParameters(*parameters, selectedLevel, mob);
    const ActorGaitSpeeds gaits = ResolveActorGaitSpeeds(definition.spawn.actorClassId, definition.spawn.movementSpeed);
    mob.walkSpeed               = gaits.walk;
    mob.movementSpeed           = gaits.run;
    mob.loot                    = definition.loot;
    mob.noExperience            = definition.noExperience;
    mob.noAutoAttack            = false;
    mob.noCast                  = false;
    mob.standbackRange          = MobState{}.standbackRange;
    mob.isNotorious             = definition.isNotorious;
    mob.hpPerMille              = definition.spawn.hpPerMille;
    mob.skillListId             = definition.skillListId;
    mob.spellListId             = definition.spellListId;
    mob.combatDelayMs           = definition.combatDelayMs;
    mob.combatDamageMultiplier  = definition.combatDamageMultiplier;
    mob.scriptDamageBase.reset();
    mob.tp = 0U;
    mob.ResetLinkState();
    mob.noLink               = false;
    mob.linkRadiusYalms      = kDefaultMobLinkRadiusYalms;
    mob.isCaster             = definition.isCaster;
    mob.isHostile            = definition.isHostile &&
                               definition.spawn.battleKind == ScriptActorBattleKind::HostileBattleNpc;
    mob.allegiance           = definition.allegiance;
    mob.behaviorFlags        = definition.behaviorFlags;
    mob.detectionRangeYalms  = definition.detectionRangeYalms;
    mob.engageContentGroupId = definition.engageContentGroupId;
    mob.currentAIState       = MobAIState::Idle;
    ApplyMobSpawnModifiers(mob, definition.modifiers);
    mob.claim.reset();
    ReleaseMonsterGroupMember(mob.actorId, nullptr);

    if (definition.bnpcId != 0U)
    {
        AmbientMobRuntimeState& lifecycle =
            definition.contentInstanceId != 0
                ? ambientMobInstanceRuntimeStates_[AmbientMobLifecycleKey(definition)]
                : ambientMobRuntimeStates_[AmbientMobLifecycleKey(definition)];
        ambientSpawnHandler_.CancelRespawn(AmbientMobLifecycleKey(definition));
        lifecycle.manualSpawnOverride      = ignoreConditions;
        lifecycle.registrationGeneration   = mob.registrationGeneration;
        lifecycle.automaticRespawnDisabled = false;
        lifecycle.conditionDespawnPending  = false;
    }
    if (!slotKey.empty())
    {
        AmbientMobSlotRuntimeState& slot =
            ambientMobSlotRuntimeStates_[slotKey];
        slot.activeBnpcId             = AmbientMobLifecycleKey(definition);
        slot.registrationGeneration   = mob.registrationGeneration;
        slot.automaticRespawnDisabled = false;
        ambientSpawnHandler_.CancelSlotRespawn(slotKey);
    }

    ambientMobSpawn_.push_back(std::move(actorSpawn));

    const MapBroadcastScope spawnScope = AmbientMobBroadcastScope(definition);
    for (const std::uint32_t sessionId : players_.SessionsInZone(definition.spawn.zoneId))
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr || !session->character.has_value())
        {
            continue;
        }
        if (definition.contentInstanceId != 0
                ? !ReceivesBroadcastScope(sessionId, spawnScope)
                : session->character->currentPrivateArea.has_value())
        {
            continue;
        }

        const CharacterPosition& playerPosition = session->character->position;
        const double             deltaX         = definition.spawn.position.x - playerPosition.x;
        const double             deltaZ         = definition.spawn.position.z - playerPosition.z;
        if ((deltaX * deltaX + deltaZ * deltaZ) >
            (kAmbientMobStreamRadiusYalms * kAmbientMobStreamRadiusYalms))
        {
            continue;
        }
        if (std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), definition.spawn.actorId) != session->streamedActorIds.end())
        {
            continue;
        }

        std::vector<protocol::SubPacket> sends;
        for (const ScriptActorSpawnEntry& entry : spawnPlan.entries)
        {
            sends.push_back(*entry.packet);
        }
        session->streamedActorIds.push_back(definition.spawn.actorId);
        AppendPendingSessionSends(sessionId, std::move(sends));
    }

    return true;
}

bool MapRuntime::DespawnAmbientMobDefinition(
    const AmbientMobSpawn& definition,
    const bool             conditionEnded,
    const bool             broadcastToZone)
{
    const std::uint32_t actorId = definition.spawn.actorId;
    const MobState*     mob     = mobs_.Get(actorId);
    if (mob == nullptr && definition.bnpcId == 0U)
    {
        return false;
    }

    if (definition.bnpcId != 0U)
    {
        AmbientMobRuntimeState& lifecycle =
            (definition.contentInstanceId != 0
                 ? ambientMobInstanceRuntimeStates_[AmbientMobLifecycleKey(definition)]
                 : ambientMobRuntimeStates_[AmbientMobLifecycleKey(definition)]);
        ambientSpawnHandler_.CancelRespawn(AmbientMobLifecycleKey(definition));
        lifecycle.manualSpawnOverride     = false;
        lifecycle.conditionDespawnPending = false;
        if (!conditionEnded)
        {
            lifecycle.manualSuppressed = true;
        }
    }

    const std::string slotKey = BuildAmbientMobSlotKey(definition);
    if (!slotKey.empty())
    {
        ambientSpawnHandler_.CancelSlotRespawn(slotKey);
        AmbientMobSlotRuntimeState& slot =
            ambientMobSlotRuntimeStates_[slotKey];
        if (slot.activeBnpcId == AmbientMobLifecycleKey(definition))
        {
            slot.activeBnpcId             = 0U;
            slot.registrationGeneration   = 0U;
            slot.automaticRespawnDisabled = false;
        }
    }

    if (mob == nullptr)
    {
        return true;
    }

    std::optional<protocol::SubPacket> removePacket =
        protocol::map::BuildRemoveActorPacket(actorId);
    if (!removePacket.has_value())
    {
        return false;
    }

    const std::vector<std::uint32_t> audience =
        broadcastToZone
            ? ResolveBroadcastAudience(
                  definition.spawn.zoneId, AmbientMobBroadcastScope(definition), 0, mob->position)
            : std::vector<std::uint32_t>{};
    mobs_.Remove(actorId);
    RemoveAmbientMobSpawn(actorId);
    if (definition.contentInstanceId == 0 || AmbientMobBroadcastScope(definition).contentInstanceId == 0)
    {
        RemoveActorFromStreams(
            actorId,
            &*removePacket,
            0,
            nullptr,
            broadcastToZone ? &audience : nullptr);
    }
    else
    {
        // Private instance traffic is scoped by content identity below;
        // unscoped stream removal would leak the packet across instances.
        RemoveActorFromStreams(actorId);
    }
    if (broadcastToZone)
    {
        BroadcastToZoneAudience(definition.spawn.zoneId, { *removePacket }, audience);
    }
    ReleaseMonsterGroupMember(actorId, nullptr);
    return true;
}

void MapRuntime::ScheduleAmbientMobRespawn(
    const AmbientMobSpawn& definition,
    const std::uint64_t    nowMillis,
    const std::uint64_t    registrationGeneration)
{
    const auto* area = FindLiveAmbientContentArea(definition.contentInstanceId);
    if (area && area->publicEvent)
    {
        ambientMobInstanceRuntimeStates_[AmbientMobLifecycleKey(definition)].automaticRespawnDisabled = true;
        return;
    }
    const std::string slotKey = BuildAmbientMobSlotKey(definition);
    if (slotKey.empty())
    {
        AmbientMobRuntimeState& lifecycle =
            (definition.contentInstanceId != 0
                 ? ambientMobInstanceRuntimeStates_[AmbientMobLifecycleKey(definition)]
                 : ambientMobRuntimeStates_[AmbientMobLifecycleKey(definition)]);
        lifecycle.registrationGeneration = registrationGeneration;
        lifecycle.automaticRespawnDisabled =
            !ambientSpawnHandler_.ScheduleRespawn(
                AmbientMobLifecycleKey(definition),
                nowMillis,
                definition.respawnTimeSeconds,
                registrationGeneration);
        return;
    }

    AmbientMobSlotRuntimeState& slot =
        ambientMobSlotRuntimeStates_[slotKey];
    slot.activeBnpcId           = 0U;
    slot.registrationGeneration = registrationGeneration;
    slot.automaticRespawnDisabled =
        !ambientSpawnHandler_.ScheduleSlotRespawn(
            slotKey,
            nowMillis,
            definition.respawnTimeSeconds,
            registrationGeneration);
}

void MapRuntime::ReconcileAmbientMobSlots(const std::uint64_t nowMillis)
{
    std::unordered_map<std::string, std::vector<std::uint32_t>> candidatesBySlot;
    for (const auto& [bnpcId, definition] : ambientMobDefinitions_)
    {
        if (!definition.privateAreaName.empty())
        {
            continue;
        }
        const std::string slotKey = BuildAmbientMobSlotKey(definition);
        if (!slotKey.empty())
        {
            candidatesBySlot[slotKey].push_back(bnpcId);
        }
    }
    for (const auto& [actorId, definition] : ambientMobInstanceDefinitions_)
    {
        const std::string slotKey = BuildAmbientMobSlotKey(definition);
        if (!slotKey.empty())
        {
            candidatesBySlot[slotKey].push_back(actorId);
        }
    }

    const auto findDefinition = [this](const std::uint32_t key)
        -> const AmbientMobSpawn*
    {
        const auto instance = ambientMobInstanceDefinitions_.find(key);
        if (instance != ambientMobInstanceDefinitions_.end())
        {
            return &instance->second;
        }
        const auto authored = ambientMobDefinitions_.find(key);
        return authored != ambientMobDefinitions_.end() ? &authored->second : nullptr;
    };

    const auto findLifecycle = [this](const AmbientMobSpawn& definition)
        -> AmbientMobRuntimeState&
    {
        const std::uint32_t key = AmbientMobLifecycleKey(definition);
        return definition.contentInstanceId != 0
                   ? ambientMobInstanceRuntimeStates_[key]
                   : ambientMobRuntimeStates_[key];
    };

    for (auto& [slotKey, candidates] : candidatesBySlot)
    {
        std::sort(candidates.begin(), candidates.end());
        AmbientMobSlotRuntimeState& slot =
            ambientMobSlotRuntimeStates_[slotKey];
        if (slot.activeBnpcId != 0U)
        {
            const AmbientMobSpawn* definition = findDefinition(slot.activeBnpcId);
            if (definition == nullptr)
            {
                slot.activeBnpcId = 0U;
                continue;
            }
            const MobState* mob = mobs_.Get(definition->spawn.actorId);
            if (mob == nullptr)
            {
                slot.activeBnpcId = 0U;
                continue;
            }
            AmbientMobRuntimeState& lifecycle =
                findLifecycle(*definition);
            const bool eligible = AmbientMobConditionsEligible(*definition, nowMillis);
            if (lifecycle.manualSpawnOverride)
            {
                continue;
            }
            const bool inCombat = mob->currentAIState == MobAIState::Aggro ||
                                  mob->currentAIState == MobAIState::Engaged;
            if (definition->despawnOnConditionLoss &&
                (lifecycle.conditionDespawnPending || !eligible))
            {
                if (inCombat)
                {
                    lifecycle.conditionDespawnPending = true;
                }
                else
                {
                    static_cast<void>(DespawnAmbientMobDefinition(*definition, true, true));
                }
            }
            continue;
        }

        if (slot.automaticRespawnDisabled)
        {
            continue;
        }
        if (ambientSpawnHandler_.SlotRespawnPending(slotKey) &&
            !ambientSpawnHandler_.SlotRespawnReady(
                slotKey,
                nowMillis,
                slot.registrationGeneration))
        {
            continue;
        }

        std::vector<std::uint32_t> eligible;
        for (const std::uint32_t definitionKey : candidates)
        {
            const AmbientMobSpawn* definition = findDefinition(definitionKey);
            if (definition == nullptr)
            {
                continue;
            }
            const AmbientMobRuntimeState& lifecycle = findLifecycle(*definition);
            if (!lifecycle.manualSuppressed &&
                AmbientMobConditionsEligible(*definition, nowMillis))
            {
                eligible.push_back(definitionKey);
            }
        }
        if (eligible.empty() || !ambientMobSlotSelector_)
        {
            continue;
        }
        const std::optional<std::uint32_t> selected =
            ambientMobSlotSelector_(slotKey, std::span<const std::uint32_t>(eligible));
        if (!selected.has_value() ||
            std::find(eligible.begin(), eligible.end(), *selected) == eligible.end())
        {
            continue;
        }
        const AmbientMobSpawn* definition = findDefinition(*selected);
        if (definition != nullptr)
        {
            static_cast<void>(
                SpawnAmbientMobDefinition(*definition, nowMillis, false));
        }
    }
}

void MapRuntime::ReconcileAmbientMobInstances(const std::uint64_t nowMillis)
{
    std::unordered_map<std::uint64_t, const MapContentAreaState*> liveAreas;
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        const MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr)
        {
            continue;
        }
        for (const MapContentAreaState& area : session->contentAreas)
        {
            if (!area.isFinished && ContentInstanceIdOf(area) != 0)
            {
                liveAreas.emplace(ContentInstanceIdOf(area), &area);
            }
        }
    }

    for (auto it = ambientMobInstanceDefinitions_.begin();
         it != ambientMobInstanceDefinitions_.end();)
    {
        const AmbientMobSpawn& definition = it->second;
        if (liveAreas.find(definition.contentInstanceId) != liveAreas.end())
        {
            ++it;
            continue;
        }

        static_cast<void>(DespawnAmbientMobDefinition(definition, false, false));
        ambientMobInstanceRuntimeStates_.erase(
            AmbientMobLifecycleKey(definition));
        it = ambientMobInstanceDefinitions_.erase(it);
    }

    for (const auto& [contentInstanceId, area] : liveAreas)
    {
        if (area->publicEvent)
        {
            continue;
        }
        for (const auto& [bnpcId, definition] : ambientMobDefinitions_)
        {
            static_cast<void>(bnpcId);
            if (definition.privateAreaName.empty() ||
                definition.spawn.zoneId != area->parentZoneId ||
                definition.privateAreaName != area->areaName ||
                definition.privateAreaLevel != area->privateAreaType)
            {
                continue;
            }

            const AmbientMobSpawn instance =
                MakeAmbientMobInstanceSpawn(definition, *area);
            if (ambientMobInstanceDefinitions_.find(instance.spawn.actorId) ==
                ambientMobInstanceDefinitions_.end())
            {
                ambientMobInstanceDefinitions_.emplace(
                    instance.spawn.actorId,
                    instance);
            }
            static_cast<void>(contentInstanceId);
        }
    }

    for (const auto& [actorId, definition] : ambientMobInstanceDefinitions_)
    {
        static_cast<void>(actorId);
        if (!definition.sharedSlotKey.empty())
        {
            continue;
        }

        AmbientMobRuntimeState& lifecycle =
            ambientMobInstanceRuntimeStates_[AmbientMobLifecycleKey(definition)];
        const MobState* mob      = mobs_.Get(definition.spawn.actorId);
        const bool      eligible = AmbientMobConditionsEligible(definition, nowMillis);
        if (mob != nullptr)
        {
            if (mob->currentAIState == MobAIState::Dead)
            {
                continue;
            }
            const bool inCombat = mob->currentAIState == MobAIState::Aggro ||
                                  mob->currentAIState == MobAIState::Engaged;
            if (lifecycle.manualSpawnOverride)
            {
                continue;
            }
            if (definition.despawnOnConditionLoss &&
                (lifecycle.conditionDespawnPending || !eligible))
            {
                if (inCombat)
                {
                    lifecycle.conditionDespawnPending = true;
                }
                else
                {
                    static_cast<void>(DespawnAmbientMobDefinition(definition, true, true));
                }
            }
            continue;
        }

        if (lifecycle.manualSuppressed || lifecycle.automaticRespawnDisabled || !eligible)
        {
            continue;
        }
        if (ambientSpawnHandler_.RespawnPending(AmbientMobLifecycleKey(definition)) &&
            !ambientSpawnHandler_.RespawnReady(
                AmbientMobLifecycleKey(definition),
                nowMillis,
                lifecycle.registrationGeneration))
        {
            continue;
        }
        if (SpawnAmbientMobDefinition(definition, nowMillis, false))
        {
            ambientSpawnHandler_.CancelRespawn(AmbientMobLifecycleKey(definition));
        }
    }
}

void MapRuntime::ReconcileAmbientMobSpawns(const std::uint64_t nowMillis)
{
    for (const auto& [bnpcId, definition] : ambientMobDefinitions_)
    {
        if (!definition.sharedSlotKey.empty() || !definition.privateAreaName.empty())
        {
            continue;
        }
        AmbientMobRuntimeState& lifecycle =
            definition.contentInstanceId != 0
                ? ambientMobInstanceRuntimeStates_[AmbientMobLifecycleKey(definition)]
                : ambientMobRuntimeStates_[bnpcId];
        const MobState* mob      = mobs_.Get(definition.spawn.actorId);
        const bool      eligible = AmbientMobConditionsEligible(definition, nowMillis);

        if (mob != nullptr)
        {
            if (mob->currentAIState == MobAIState::Dead)
            {
                continue;
            }
            const bool inCombat = mob->currentAIState == MobAIState::Aggro ||
                                  mob->currentAIState == MobAIState::Engaged;
            if (lifecycle.manualSpawnOverride)
            {
                continue;
            }
            if (definition.despawnOnConditionLoss &&
                (lifecycle.conditionDespawnPending || !eligible))
            {
                if (inCombat)
                {
                    lifecycle.conditionDespawnPending = true;
                }
                else
                {
                    static_cast<void>(DespawnAmbientMobDefinition(definition, true, true));
                }
            }
            continue;
        }

        if (lifecycle.manualSuppressed || lifecycle.automaticRespawnDisabled)
        {
            continue;
        }
        if (!eligible)
        {
            continue;
        }
        const std::uint32_t lifecycleKey = AmbientMobLifecycleKey(definition);
        if (ambientSpawnHandler_.RespawnPending(lifecycleKey) &&
            !ambientSpawnHandler_.RespawnReady(
                lifecycleKey,
                nowMillis,
                lifecycle.registrationGeneration))
        {
            continue;
        }
        if (SpawnAmbientMobDefinition(definition, nowMillis, false))
        {
            ambientSpawnHandler_.CancelRespawn(lifecycleKey);
        }
    }
    ReconcileAmbientMobInstances(nowMillis);
    ReconcileAmbientMobSlots(nowMillis);
}

void MapRuntime::SetMobSpeciesTemplates(std::unordered_map<std::uint32_t, AmbientMobSpawn> templates)
{
    mobSpeciesTemplates_ = std::move(templates);
}

void MapRuntime::SetAmbientMobSpawns(std::vector<AmbientMobSpawn> spawns)
{
    for (const ScriptActorSpawnDefinition& actor : ambientMobSpawn_)
    {
        if (actor.contentInstanceId != 0)
        {
            continue;
        }
        const std::optional<protocol::SubPacket> removePacket =
            protocol::map::BuildRemoveActorPacket(actor.actorId);
        RemoveActorFromStreams(
            actor.actorId,
            removePacket.has_value() ? &*removePacket : nullptr);
        mobs_.Remove(actor.actorId);
        ReleaseMonsterGroupMember(actor.actorId, nullptr);
    }
    for (const auto& [bnpcId, spawn] : ambientMobDefinitions_)
    {
        static_cast<void>(bnpcId);
        const std::optional<protocol::SubPacket> removePacket =
            protocol::map::BuildRemoveActorPacket(spawn.spawn.actorId);
        const MobState*         mob = mobs_.Get(spawn.spawn.actorId);
        const CharacterPosition position =
            mob != nullptr ? mob->position : spawn.spawn.position;
        if (spawn.contentInstanceId == 0)
        {
            RemoveActorFromStreams(
                spawn.spawn.actorId,
                removePacket.has_value() ? &*removePacket : nullptr);
        }
        else
        {
            RemoveActorFromStreams(spawn.spawn.actorId);
            if (removePacket.has_value() && mob != nullptr)
            {
                BroadcastToZone(
                    spawn.spawn.zoneId,
                    { *removePacket },
                    0,
                    position,
                    AmbientMobBroadcastScope(spawn));
            }
        }
        mobs_.Remove(spawn.spawn.actorId);
        ReleaseMonsterGroupMember(spawn.spawn.actorId, nullptr);
    }
    for (const auto& [actorId, spawn] : ambientMobInstanceDefinitions_)
    {
        static_cast<void>(actorId);
        const std::optional<protocol::SubPacket> removePacket =
            protocol::map::BuildRemoveActorPacket(spawn.spawn.actorId);
        const MobState*         mob = mobs_.Get(spawn.spawn.actorId);
        const CharacterPosition position =
            mob != nullptr ? mob->position : spawn.spawn.position;
        RemoveActorFromStreams(spawn.spawn.actorId);
        if (removePacket.has_value() && mob != nullptr)
        {
            BroadcastToZone(
                spawn.spawn.zoneId,
                { *removePacket },
                0,
                position,
                AmbientMobBroadcastScope(spawn));
        }
        mobs_.Remove(spawn.spawn.actorId);
        ReleaseMonsterGroupMember(spawn.spawn.actorId, nullptr);
    }

    ambientMobDefinitions_.clear();
    ambientMobBnpcIdsByActorId_.clear();
    ambientMobInstanceDefinitions_.clear();
    ambientMobRuntimeStates_.clear();
    ambientMobInstanceRuntimeStates_.clear();
    ambientMobSlotRuntimeStates_.clear();
    ambientSpawnHandler_.Clear();
    ambientMobSpawn_.clear();
    ambientMobSpawn_.reserve(spawns.size());

    const std::uint64_t nowMillis = CurrentMillisecondsUtc();
    for (AmbientMobSpawn& spawn : spawns)
    {
        if (spawn.bnpcId != 0U)
        {
            ambientMobDefinitions_.insert_or_assign(spawn.bnpcId, std::move(spawn));
        }
        else
        {
            static_cast<void>(SpawnAmbientMobDefinition(spawn, nowMillis, false));
        }
    }
    for (const auto& [bnpcId, definition] : ambientMobDefinitions_)
    {
        ambientMobBnpcIdsByActorId_.emplace(definition.spawn.actorId, bnpcId);
    }

    ReconcileAmbientMobSpawns(nowMillis);
}

void MapRuntime::SetAmbientMobSlotSelector(
    AmbientMobSlotSelector selector)
{
    ambientMobSlotSelector_ = std::move(selector);
    ReconcileAmbientMobSpawns(CurrentMillisecondsUtc());
}

void MapRuntime::SetMobSpawnPoints(MobSpawnPoints catalog)
{
    mobSpawnPoints_ = std::move(catalog);
}

const MobSpawnPoints& MapRuntime::BattleNpcSpawns() const
{
    return mobSpawnPoints_;
}

void MapRuntime::SetBattleNpcAppearances(
    std::unordered_map<std::uint32_t, CharacterAppearance> appearances)
{
    battleNpcAppearances_ = std::move(appearances);
}

const CharacterAppearance* MapRuntime::LookupBattleNpcAppearance(
    std::uint32_t actorClassId) const
{
    const auto found = battleNpcAppearances_.find(actorClassId);
    if (found == battleNpcAppearances_.end())
    {
        return nullptr;
    }

    return &found->second;
}

bool MapRuntime::ApplyLuaWorldManagerSpawnAmbientMob(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const AmbientMobSpawn* definition =
        ResolveAmbientMobDefinitionForSession(action.battleNpcId, status.sessionId);
    if (definition == nullptr || action.battleNpcId == 0U)
    {
        SetLuaActionFailure(result, status, "WorldManagerSpawnAmbientMob");
        return false;
    }

    if (mobs_.Get(definition->spawn.actorId) != nullptr)
    {
        SetLuaActionFailure(result, status, "WorldManagerSpawnAmbientMob");
        return false;
    }

    const std::uint32_t     lifecycleKey = AmbientMobLifecycleKey(*definition);
    AmbientMobRuntimeState& lifecycle =
        definition->contentInstanceId != 0
            ? ambientMobInstanceRuntimeStates_[lifecycleKey]
            : ambientMobRuntimeStates_[lifecycleKey];
    lifecycle.manualSuppressed         = false;
    lifecycle.automaticRespawnDisabled = false;
    lifecycle.conditionDespawnPending  = false;
    ambientSpawnHandler_.CancelRespawn(lifecycleKey);
    if (!SpawnAmbientMobDefinition(*definition, CurrentMillisecondsUtc(), true))
    {
        SetLuaActionFailure(result, status, "WorldManagerSpawnAmbientMob");
        return false;
    }

    return true;
}

bool MapRuntime::ApplyLuaWorldManagerDespawnAmbientMob(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const AmbientMobSpawn* definition =
        ResolveAmbientMobDefinitionForSession(action.battleNpcId, status.sessionId);
    if (definition == nullptr || action.battleNpcId == 0U)
    {
        SetLuaActionFailure(result, status, "WorldManagerDespawnAmbientMob");
        return false;
    }

    if (!DespawnAmbientMobDefinition(
            *definition,
            false,
            definition->contentInstanceId != 0))
    {
        SetLuaActionFailure(result, status, "WorldManagerDespawnAmbientMob");
        return false;
    }

    return true;
}

[[nodiscard]] bool IsNativeMobModifier(std::uint32_t modifierId) noexcept
{
    switch (modifierId)
    {
        case kLinkRadiusMobModifierId:
        case kNoMoveMobModifierId:
        case kNoExpMobModifierId:
        case kNoAutoAttackMobModifierId:
        case kNoLinkMobModifierId:
        case kAllyAssistMobModifierId:
        case kDeathDelayMobModifierId:
        case kKeepCorpseMobModifierId:
        case kDeathStateMobModifierId:
        case kNoCastMobModifierId:
        case kStandbackRangeMobModifierId:
        case kDeathFadeMobModifierId:
        case kCorpseMsMobModifierId:
        case kDeathFadeDelayMobModifierId:
        case kRetailKoMobModifierId:
        case kDeathStatusLossMobModifierId:
        case kDeathTextMobModifierId:
            return true;
        default:
            return false;
    }
}

void ApplyNativeMobModifier(MobState& mob, std::uint32_t modifierId, std::int32_t value)
{
    const auto positive = [value]() -> std::uint32_t
    {
        return value > 0 ? static_cast<std::uint32_t>(value) : 0U;
    };
    switch (modifierId)
    {
        case kNoAutoAttackMobModifierId:
            mob.noAutoAttack = value != 0;
            break;
        case kAllyAssistMobModifierId:
            mob.assistsPlayers = value != 0;
            break;
        case kNoExpMobModifierId:
            mob.noExperience = value != 0;
            break;
        case kNoLinkMobModifierId:
            mob.noLink = value != 0;
            break;
        case kNoMoveMobModifierId:
            mob.noMove = value != 0;
            break;
        case kNoCastMobModifierId:
            mob.noCast = value != 0;
            break;
        case kStandbackRangeMobModifierId:
            mob.standbackRange = value > 0 ? static_cast<double>(value) : MobState{}.standbackRange;
            break;
        case kDeathStateMobModifierId:
            mob.deathMainState = positive();
            break;
        case kKeepCorpseMobModifierId:
            mob.keepCorpse = value != 0;
            break;
        case kDeathDelayMobModifierId:
            mob.deathDelayMs = positive();
            break;
        case kDeathFadeMobModifierId:
            mob.deathFadeAnimation = positive();
            break;
        case kCorpseMsMobModifierId:
            mob.corpseMs = positive();
            break;
        case kDeathFadeDelayMobModifierId:
            mob.deathFadeDelayMs = positive();
            break;
        case kRetailKoMobModifierId:
            mob.retailKo = value != 0;
            break;
        case kDeathStatusLossMobModifierId:
            mob.deathStatusLossId = positive();
            break;
        case kDeathTextMobModifierId:
            mob.deathTextId = value > 0 && value <= 0xFFFF ? static_cast<std::uint16_t>(value) : std::uint16_t{ 0U };
            break;
        case kLinkRadiusMobModifierId:
            mob.linkRadiusYalms = value > 0 ? static_cast<double>(value) : kDefaultMobLinkRadiusYalms;
            break;
        default:
            break;
    }
}

void ApplyMobSpawnModifiers(MobState& mob, std::span<const data::pools::Modifier> modifiers)
{
    for (const data::pools::Modifier& row : modifiers)
    {
        if (row.isMobModifier)
        {
            ApplyNativeMobModifier(mob, row.id, row.value);
        }
        else if (row.value != 0)
        {
            mob.mobModifiers[row.id] = row.value;
        }
        else
        {
            mob.mobModifiers.erase(row.id);
        }
    }
}

} // namespace bahamut::map
