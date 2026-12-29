#include "map_runtime.h"

#include "actor/actor_event_conditions.h"
#include "actor/quest_broadcast.h"
#include "actor/quest_enpc_registry.h"
#include "battle/battle_entity.h"
#include "battle/combat_status.h"
#include "lua/gathering_actor_spawn.h"
#include "map_runtime_internal.h"
#include "map_runtime_movement.h"
#include "mob/mob_parts.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "protocol/game/s2c/0x0006_mass_delete_actor_start.h"
#include "protocol/game/s2c/0x0007_delete_all_actors.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/game/s2c/mass_delete_actor.h"
#include "protocol/sub_packet.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::ActorMatchesSessionPrivateArea;
using runtime_detail::ActorQuestGateOpen;
using runtime_detail::AppendKeepListMassDelete;
using runtime_detail::AppendQuestEnpcOverlayPackets;
using runtime_detail::AppendScriptActorSpawnPackets;
using runtime_detail::AttachContentActorSpawnMetadata;
using runtime_detail::CanProjectDirector;
using runtime_detail::CollectSeamlessKeepActorIds;
using runtime_detail::DistanceSqXz;
using runtime_detail::GatheringActorInteractionEnable;
using runtime_detail::HasStreamPinningPushTrigger;
using runtime_detail::IsEventStatusOrQuestGraphicPacket;
using runtime_detail::IsPacketOpcode;
using runtime_detail::kActorStreamRadiusYalms;
using runtime_detail::kActorStreamRemovalRadiusYalms;
using runtime_detail::LiveSpawnActorPosition;
using runtime_detail::LuaEnpcBatchScope;
using runtime_detail::MakeContentActorSpawnDefinition;
using runtime_detail::MakeDirectorSpawnDefinition;
using runtime_detail::ResolvedSpawnDefinition;
using runtime_detail::ResolveSpawnDefinitions;
using runtime_detail::SpawnActorLiveState;
using runtime_detail::StarterContentSpawnsBaseZoneStage;
using runtime_detail::StreamPrunePinnedActorIds;
using runtime_detail::ZoneInSpawnStreamCenter;

namespace runtime_detail
{

// 0x0006, the keep list, then 0x0007, which deletes every actor the list
// leaves out. Appends to out only when every packet built.
[[nodiscard]] bool AppendKeepListMassDelete(
    std::vector<protocol::SubPacket>& out,
    const std::uint32_t               sourceActorId,
    std::vector<std::uint32_t>        keepIds)
{
    std::sort(keepIds.begin(), keepIds.end());
    keepIds.erase(std::unique(keepIds.begin(), keepIds.end()), keepIds.end());

    std::vector<protocol::SubPacket>   massDelete;
    std::optional<protocol::SubPacket> startPacket =
        protocol::map::BuildMassDeleteActorStartPacket(sourceActorId);
    if (!startPacket.has_value())
    {
        return false;
    }
    massDelete.push_back(std::move(*startPacket));

    // Retail shape (xivl-captures:derived/sequences.json move_out_of_room.pcapng): uncounted 32 or 16 id blocks, then counted 8s.
    constexpr std::size_t kCountedChunkSize = 8;
    constexpr std::size_t kCountedTailLimit = protocol::map::kMassDeleteActorX16Capacity;
    std::size_t           offset            = 0;
    while (keepIds.size() - offset > kCountedTailLimit)
    {
        const std::size_t remaining = keepIds.size() - offset;
        const bool        wide      = remaining >= protocol::map::kMassDeleteActorX32Capacity;
        const std::size_t take =
            wide ? protocol::map::kMassDeleteActorX32Capacity : protocol::map::kMassDeleteActorX16Capacity;
        const std::span<const std::uint32_t> block(keepIds.data() + offset, take);
        std::optional<protocol::SubPacket>   blockPacket =
            wide ? protocol::map::BuildMassDeleteActorX32Packet(sourceActorId, block)
                 : protocol::map::BuildMassDeleteActorX16Packet(sourceActorId, block);
        if (!blockPacket.has_value())
        {
            return false;
        }
        massDelete.push_back(std::move(*blockPacket));
        offset += take;
    }
    for (; offset < keepIds.size(); offset += kCountedChunkSize)
    {
        const std::size_t                  chunkEnd = std::min(offset + kCountedChunkSize, keepIds.size());
        std::span<const std::uint32_t>     chunk(keepIds.data() + offset, chunkEnd - offset);
        std::optional<protocol::SubPacket> chunkPacket =
            protocol::map::BuildMassDeleteActorX11Packet(sourceActorId, chunk);
        if (!chunkPacket.has_value())
        {
            return false;
        }
        massDelete.push_back(std::move(*chunkPacket));
    }

    std::optional<protocol::SubPacket> endPacket =
        protocol::map::BuildDeleteAllActorsPacket(sourceActorId);
    if (!endPacket.has_value())
    {
        return false;
    }
    massDelete.push_back(std::move(*endPacket));
    out.insert(out.end(), std::make_move_iterator(massDelete.begin()), std::make_move_iterator(massDelete.end()));
    return true;
}

[[nodiscard]] const CharacterPosition& LiveSpawnActorPosition(
    const std::uint32_t                                         actorId,
    const CharacterPosition&                                    spawnPosition,
    const MobState*                                             mob,
    const std::unordered_map<std::uint32_t, CharacterPosition>* overrides)
{
    if (mob != nullptr)
    {
        return mob->position;
    }
    if (overrides != nullptr)
    {
        if (const auto found = overrides->find(actorId); found != overrides->end())
        {
            return found->second;
        }
    }
    return spawnPosition;
}

[[nodiscard]] double DistanceSqXz(const CharacterPosition& a, const CharacterPosition& b)
{
    const double dx = a.x - b.x;
    const double dz = a.z - b.z;
    return (dx * dx) + (dz * dz);
}

[[nodiscard]] bool ActorMatchesSessionPrivateArea(
    const ScriptActorSpawnDefinition& actor,
    const MapSession&                 session)
{
    std::string_view sessionPrivateAreaName;
    std::uint32_t    sessionPrivateAreaType = 0;
    if (session.character.has_value() && session.character->currentPrivateArea.has_value())
    {
        sessionPrivateAreaName = *session.character->currentPrivateArea;
        sessionPrivateAreaType = session.character->currentPrivateAreaType;
    }

    if (sessionPrivateAreaName.empty())
    {
        return actor.privateAreaName.empty();
    }

    if (actor.contentInstanceId != 0 &&
        (!session.character.has_value() ||
         session.character->currentContentInstanceId != actor.contentInstanceId))
    {
        return false;
    }

    if (actor.privateAreaName.empty())
    {
        return false;
    }

    return actor.privateAreaName == sessionPrivateAreaName && actor.privateAreaLevel == sessionPrivateAreaType;
}

[[nodiscard]] bool ActorQuestGateOpen(
    const ScriptActorSpawnDefinition& actor,
    const MapSession&                 session)
{
    return actor.requiredQuestIds.empty() || SessionHoldsAnyScenarioQuest(session, actor.requiredQuestIds);
}

[[nodiscard]] bool QuestEnpcEntryMatchesActor(
    const QuestEnpcRegistryEntry&     entry,
    const ScriptActorSpawnDefinition& actor)
{
    const bool entryNamesUniqueIds = !entry.uniqueId.empty() || !entry.altUniqueIds.empty();
    if (entryNamesUniqueIds)
    {
        if (actor.uniqueId.empty())
        {
            return false;
        }

        return entry.uniqueId == actor.uniqueId ||
               std::find(entry.altUniqueIds.begin(), entry.altUniqueIds.end(), actor.uniqueId) !=
                   entry.altUniqueIds.end();
    }

    return entry.actorId != 0 && entry.actorId == actor.actorId;
}

void AppendQuestEnpcOverlayPackets(
    std::vector<protocol::SubPacket>& out,
    const MapSession&                 session,
    const ScriptActorSpawnDefinition& actor,
    const QuestEnpcRegistry&          enpcRegistry)
{
    for (const auto& [questId, quest] : session.activeQuests)
    {
        for (const auto& [key, enpc] : quest.state.Current())
        {
            const QuestEnpcRegistryEntry* entry = enpcRegistry.Lookup(enpc.actorClassId);
            if (entry == nullptr || !QuestEnpcEntryMatchesActor(*entry, actor) ||
                quest.state.FindEnpcForActor(enpc.actorClassId, actor.uniqueId) != &enpc)
            {
                continue;
            }

            QuestEnpcBroadcast broadcast = BuildQuestEnpcUpdateBroadcast(
                actor.actorId,
                entry->conditions,
                QuestFlagGraphicFromByte(enpc.questFlagType),
                ActorEventConditionEnables{
                    enpc.isTalkEnabled, true, enpc.isEmoteEnabled, enpc.isPushEnabled });
            if (!broadcast.Succeeded())
            {
                continue;
            }

            for (protocol::SubPacket& packet : broadcast.packets)
            {
                out.push_back(std::move(packet));
            }
        }
    }
}

[[nodiscard]] bool AppendScriptActorSpawnPackets(
    std::vector<protocol::SubPacket>&              out,
    MapRuntimeError&                               error,
    MapSession&                                    session,
    std::uint32_t                                  zoneId,
    const std::vector<ScriptActorSpawnDefinition>& source,
    const QuestEnpcRegistry*                       enpcRegistry,
    const std::optional<CharacterPosition>&        streamCenter,
    double                                         streamRadius,
    bool                                           isContinuousStream,
    const IMapLuaRuntime*                          dolRuntime,
    const SpawnActorLiveState&                     live)
{
    const std::span<const MapLuaGatheringPointActorBinding> gatheringBindings =
        dolRuntime != nullptr ? dolRuntime->GatheringPointActorBindings()
                              : std::span<const MapLuaGatheringPointActorBinding>{};
    for (const ScriptActorSpawnDefinition& actor : source)
    {
        if (actor.zoneId != zoneId || !ActorMatchesSessionPrivateArea(actor, session) ||
            !ActorQuestGateOpen(actor, session))
        {
            continue;
        }

        bool isTruthGatheringActor = false;
        if (dolRuntime != nullptr)
        {
            const auto binding = std::find_if(
                gatheringBindings.begin(), gatheringBindings.end(), [&actor](const MapLuaGatheringPointActorBinding& candidate)
                {
                    return candidate.actorId == actor.actorId;
                });
            if (binding != gatheringBindings.end())
            {
                if (!IsDolGatheringPointSelected(*dolRuntime, session, binding->zoneId, binding->pointId))
                {
                    continue;
                }
                isTruthGatheringActor = binding->hidden || binding->requiresTruth;
            }
        }

        const MobState* mob = live.mobs != nullptr ? live.mobs->Get(actor.actorId) : nullptr;
        if (live.requireLiveMob && (mob == nullptr || mob->IsKO()))
        {
            continue;
        }
        const CharacterPosition& livePosition =
            LiveSpawnActorPosition(actor.actorId, actor.position, mob, live.overrides);

        if (!isTruthGatheringActor && streamCenter.has_value() &&
            DistanceSqXz(livePosition, *streamCenter) > (streamRadius * streamRadius))
        {
            continue;
        }

        if (std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), actor.actorId) !=
            session.streamedActorIds.end())
        {
            continue;
        }

        // The spawn row keeps the spawn pose and full HP, so a re-stream takes both from the live actor.
        std::optional<ScriptActorSpawnDefinition> liveActor;
        if (&livePosition != &actor.position || (mob != nullptr && mob->hpMax != 0U))
        {
            liveActor.emplace(actor);
            liveActor->position = livePosition;
            if (mob != nullptr && mob->hpMax != 0U)
            {
                liveActor->hp            = static_cast<std::uint16_t>(mob->hp);
                liveActor->hpMax         = static_cast<std::uint16_t>(mob->hpMax);
                liveActor->mp            = static_cast<std::uint16_t>(mob->mp);
                liveActor->mpMax         = static_cast<std::uint16_t>(mob->mpMax);
                liveActor->level         = mob->level;
                liveActor->breakage      = BreakageByte(mob->statusEffects);
                liveActor->statusEffects = ClientStatusRows(mob->statusEffects);
            }
        }

        ScriptActorSpawnPlan plan = BuildViewerScriptActorSpawnAndInitPlan(liveActor.has_value() ? *liveActor : actor, session, dolRuntime);
        if (!plan.Succeeded())
        {
            error = MapRuntimeError::PacketBuildFailed;
            return false;
        }

        for (ScriptActorSpawnEntry& entry : plan.entries)
        {
            if (!entry.packet.has_value())
            {
                error = MapRuntimeError::PacketBuildFailed;
                return false;
            }

            out.push_back(std::move(*entry.packet));
        }

        if (enpcRegistry != nullptr)
        {
            AppendQuestEnpcOverlayPackets(out, session, actor, *enpcRegistry);
        }

        session.streamedActorIds.push_back(actor.actorId);
        // A fresh spawn replaces any door the client had, so settle and tell it again.
        std::erase_if(session.approachDoorMarks, [&actor](const ApproachDoorMark& mark)
                      {
                          return mark.actorId == actor.actorId;
                      });
        if (isTruthGatheringActor)
        {
            session.streamedTruthGatheringActorIds.push_back(actor.actorId);
        }

        if (isContinuousStream)
        {
            for (const auto& [questId, quest] : session.activeQuests)
            {
                const QuestEnpc* enpc = quest.state.FindEnpcForActor(actor.actorClassId, actor.uniqueId);
                if (enpc == nullptr ||
                    QuestFlagGraphicFromByte(enpc->questFlagType) == QuestFlagGraphic::None)
                {
                    continue;
                }
                QuestEnpcBroadcast broadcast = BuildQuestEnpcGraphicBroadcast(
                    actor.actorId,
                    QuestFlagGraphicFromByte(enpc->questFlagType));
                if (!broadcast.Succeeded())
                {
                    continue;
                }
                for (protocol::SubPacket& packet : broadcast.packets)
                {
                    out.push_back(std::move(packet));
                }
                break;
            }
        }
    }

    return true;
}

[[nodiscard]] std::optional<CharacterPosition> ZoneInSpawnStreamCenter(const MapSession& session)
{
    if (!session.character.has_value() || session.character->currentPrivateArea.has_value())
    {
        return std::nullopt;
    }

    return session.character->position;
}

// A push trigger reaching the removal radius, or a layout box placed apart from
// the actor, must stay armed while the player is near it.
[[nodiscard]] bool HasStreamPinningPushTrigger(const ScriptActorSpawnDefinition& actor)
{
    if (!actor.eventConditions.has_value())
    {
        return false;
    }
    const ActorEventConditions& conditions = *actor.eventConditions;
    const auto                  reaches    = [](const auto& condition)
    {
        return static_cast<double>(condition.radius) >= kActorStreamRemovalRadiusYalms;
    };
    return !conditions.pushWithBoxEventConditions.empty() ||
           std::any_of(
               conditions.pushWithCircleEventConditions.begin(),
               conditions.pushWithCircleEventConditions.end(),
               reaches) ||
           std::any_of(
               conditions.pushWithFanEventConditions.begin(),
               conditions.pushWithFanEventConditions.end(),
               reaches);
}

[[nodiscard]] std::vector<std::uint32_t> StreamPrunePinnedActorIds(const MapSession& session)
{
    std::vector<std::uint32_t> pinned{
        session.currentTarget,
        session.attackTarget,
        session.currentLockedTarget,
        session.currentEventOwner,
        session.currentEventTriggerActor,
        session.lastEventUpdateTriggerActor,
        session.lastEventUpdateEventOwner,
    };
    // A duty member holds every in-place Guildleve actor regardless of range.
    const auto pinInPlaceArea = [&pinned](const MapContentAreaState& area)
    {
        if (area.inPlace && !area.isFinished)
        {
            for (const MapContentActorState& actor : area.spawnedActors)
            {
                pinned.push_back(actor.actorId);
            }
        }
    };
    for (const MapContentAreaState& area : session.contentAreas)
    {
        pinInPlaceArea(area);
    }
    if (session.guildleveParticipationView)
    {
        if (const MapContentAreaState* shared = session.guildleveParticipationView(); shared != nullptr)
        {
            pinInPlaceArea(*shared);
        }
    }
    if (session.pendingLandGatheringSource.has_value())
    {
        pinned.push_back(session.pendingLandGatheringSource->actorId);
    }
    if (session.pendingFishingSource.has_value())
    {
        pinned.push_back(session.pendingFishingSource->actorId);
    }
    if (session.activeLandGatheringSession.has_value())
    {
        pinned.push_back(session.activeLandGatheringSession->SourceActorId());
    }
    if (session.activeFishingSession.has_value())
    {
        pinned.push_back(session.activeFishingSession->SourceActorId());
    }
    for (const auto& pending : session.pendingGatheringNodeCompletions)
    {
        pinned.push_back(pending.actorId);
    }
    if (const auto& reveal = session.truthGatheringNodes.Reveal(); session.character && reveal &&
                                                                   session.truthGatheringNodes.IsRevealed(session.character->id, session.zoneId, reveal->pointId))
    {
        pinned.push_back(reveal->actorId);
    }
    return pinned;
}

// First matching row per id, in the spawn order forced, GM, then ambient.
[[nodiscard]] std::unordered_map<std::uint32_t, ResolvedSpawnDefinition> ResolveSpawnDefinitions(
    const MapSession&                              session,
    const std::unordered_set<std::uint32_t>&       actorIds,
    const std::vector<ScriptActorSpawnDefinition>& forcedInstanceSpawns,
    const std::vector<ScriptActorSpawnDefinition>& gmSpawns,
    const std::vector<ScriptActorSpawnDefinition>& ambientSpawns)
{
    std::unordered_map<std::uint32_t, ResolvedSpawnDefinition> definitions;

    const auto collect = [&](const std::vector<ScriptActorSpawnDefinition>& source, const bool ambient)
    {
        for (const ScriptActorSpawnDefinition& actor : source)
        {
            if (actorIds.contains(actor.actorId) && ActorMatchesSessionPrivateArea(actor, session))
            {
                definitions.try_emplace(actor.actorId, ResolvedSpawnDefinition{ &actor, ambient });
            }
        }
    };
    collect(forcedInstanceSpawns, false);
    collect(gmSpawns, false);
    collect(ambientSpawns, true);
    return definitions;
}

[[nodiscard]] bool IsEventStatusOrQuestGraphicPacket(const protocol::SubPacket& packet)
{
    const std::optional<std::uint16_t> opcode = packet.GameOpcode();
    return opcode.has_value() &&
           (*opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::SetEventStatus) ||
            *opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::SetActorQuestGraphic));
}

[[nodiscard]] bool IsPacketOpcode(const protocol::SubPacket& packet, const protocol::MapServerOpcode opcode)
{
    const std::optional<std::uint16_t> packetOpcode = packet.GameOpcode();
    return packetOpcode.has_value() && *packetOpcode == static_cast<std::uint16_t>(opcode);
}

// Every actor the server still records for the session, so the mass delete deletes
// only what the client holds without a server record.
[[nodiscard]] std::vector<std::uint32_t> CollectSeamlessKeepActorIds(const MapSession& session)
{
    std::vector<std::uint32_t> keepIds = {
        session.character->id,
        MakeAreaMasterActorId(session.zoneId),
        kDebugActorId,
        kWorldMasterActorId
    };
    keepIds.insert(keepIds.end(), session.streamedActorIds.begin(), session.streamedActorIds.end());
    keepIds.insert(
        keepIds.end(),
        session.streamedTruthGatheringActorIds.begin(),
        session.streamedTruthGatheringActorIds.end());
    keepIds.insert(keepIds.end(), session.knownPlayerActorIds.begin(), session.knownPlayerActorIds.end());
    for (const MapDirectorState& director : session.directors)
    {
        keepIds.push_back(director.actorId);
    }
    for (const auto& alias : session.directorActorIdAliases)
    {
        keepIds.push_back(alias.second);
    }
    keepIds.push_back(session.loginDirectorActorId);
    for (const MapContentGroupState& group : session.contentGroups)
    {
        keepIds.push_back(group.directorActorId);
    }
    if (session.sentRetainerSpawn && session.currentSpawnedRetainer.has_value())
    {
        keepIds.push_back(session.currentSpawnedRetainer->actorId);
    }
    const std::vector<std::uint32_t> pinned = StreamPrunePinnedActorIds(session);
    keepIds.insert(keepIds.end(), pinned.begin(), pinned.end());
    for (const std::optional<MapEventCoroutineWait>* wait :
         { &session.eventCoroutineWait, &session.backgroundCoroutineWait, &session.timedCoroutineWait })
    {
        if (!wait->has_value())
        {
            continue;
        }
        keepIds.push_back((*wait)->actorId);
        keepIds.push_back((*wait)->eventOwner);
        keepIds.push_back((*wait)->eventTriggerActor);
        if ((*wait)->expectedEventStart.has_value())
        {
            keepIds.push_back((*wait)->expectedEventStart->eventOwner);
        }
    }

    std::erase_if(
        keepIds,
        [](const std::uint32_t actorId)
        {
            return actorId == 0 || actorId == kInvalidActorId || actorId == protocol::map::kSetTargetNoAttackTarget;
        });
    std::sort(keepIds.begin(), keepIds.end());
    keepIds.erase(std::unique(keepIds.begin(), keepIds.end()), keepIds.end());
    return keepIds;
}

} // namespace runtime_detail

void MapRuntime::AttachContentSpawnMetadata(
    const MapContentAreaState& contentArea,
    MapContentActorState&      actor) const
{
    AttachContentActorSpawnMetadata(contentArea, actor, mobSpawnPoints_);
}

void MapRuntime::SetForcedInstanceActorSpawn(
    std::vector<ScriptActorSpawnDefinition> actors)
{
    // Startup loads persisted actors after the event's public registrations.
    for (const auto& [actorId, actor] : allSaintsWakeActors_)
    {
        if (std::none_of(actors.begin(), actors.end(), [actorId](const auto& definition)
                         {
                             return definition.actorId == actorId;
                         }))
        {
            actors.push_back(actor.definition);
        }
    }
    forcedInstanceActorSpawn_ = std::move(actors);
    RebuildQuestGateIndex();
    Movement().InvalidateApproachDoors();
}

std::size_t MapRuntime::ForcedInstanceActorSpawnCount() const noexcept
{
    return forcedInstanceActorSpawn_.size();
}

void MapRuntime::RemoveActorFromStreams(
    const std::uint32_t               actorId,
    const protocol::SubPacket*        removePacket,
    const std::uint32_t               immediateSessionId,
    std::vector<protocol::SubPacket>* immediateSends,
    const std::vector<std::uint32_t>* broadcastAudience)
{
    ForgetPartyTargetMarks(actorId);
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr)
        {
            continue;
        }
        const auto streamed = std::find(
            session->streamedActorIds.begin(),
            session->streamedActorIds.end(),
            actorId);
        if (streamed == session->streamedActorIds.end())
        {
            continue;
        }

        if (removePacket != nullptr &&
            (broadcastAudience == nullptr ||
             std::find(broadcastAudience->begin(), broadcastAudience->end(), sessionId) ==
                 broadcastAudience->end()))
        {
            if (sessionId == immediateSessionId && immediateSends != nullptr)
            {
                immediateSends->push_back(*removePacket);
            }
            else
            {
                AppendPendingSessionSends(sessionId, { *removePacket });
            }
        }

        session->streamedActorIds.erase(
            std::remove(
                session->streamedActorIds.begin(),
                session->streamedActorIds.end(),
                actorId),
            session->streamedActorIds.end());
        // A removed door spawns closed again, so nothing it was told still holds.
        std::erase_if(session->approachDoorMarks, [actorId](const ApproachDoorMark& mark)
                      {
                          return mark.actorId == actorId;
                      });
    }
}

bool MapRuntime::DispatchActorSpawnHooks(
    MapRuntimeResult&              result,
    MapSession&                    session,
    std::span<const std::uint32_t> actorIds)
{
    if (luaRuntime_ == nullptr || actorIds.empty())
    {
        return true;
    }

    std::string_view      zoneName;
    const ZoneDefinition* zone = zoneRegistry_.GetZone(session.zoneId);
    if (zone != nullptr)
    {
        zoneName = zone->zoneName;
    }

    // Scopes the whole pass so an early return discards the deferred ENpc
    // derive the spawn hooks queued instead of leaking it onto the session's
    // next batch.
    LuaEnpcBatchScope batchScope(luaRuntime_, session);

    MapLuaRuntimeStatus status = [&]()
    {
        GenericVarScopeExit overlay{ OverlayGenericVarsForHook(session.sessionId) };
        return luaRuntime_->CallActorSpawnHooks(session, session.zoneId, zoneName, actorIds);
    }();
    if (!status.executed)
    {
        return true;
    }

    const bool spawnActionsApplied = ApplyLuaRuntimeActions(result, status);
    // A rejected batch still runs its earlier actions, so the snapshot is
    // rebuilt on the flag alone rather than on a successful drain.
    if (luaPlayersInWorldStale_)
    {
        luaPlayersInWorldStale_ = false;
        RefreshLuaPlayersInWorld();
    }
    // Settles before the pending sends merge below so the ENpc broadcasts the
    // re-derivation queues reach this dispatch's result.
    batchScope.Settle(spawnActionsApplied);
    if (!spawnActionsApplied)
    {
        return false;
    }

    MergePendingClientSends(result, session);
    return true;
}

// Clears the flag before dispatching: a hook that sets it again is answered by
// the next request rather than looping here.
void MapRuntime::ConsumePendingActorSpawnHookRefresh(
    MapRuntimeResult& result,
    std::uint32_t     sessionId)
{
    MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr ||
        !(session->pendingActorSpawnHookRefresh || session->pendingQuestEnpcRefresh))
    {
        return;
    }

    const bool refreshQuestEnpcs          = session->pendingQuestEnpcRefresh;
    session->pendingActorSpawnHookRefresh = false;
    session->pendingQuestEnpcRefresh      = false;
    // Quest state just changed: a lost quest despawns its placements and a gained one streams
    // them, with the hook pass below running their onSpawn. Failures stay out of the request
    // error for the reason given on the hook pass.
    {
        const MapRuntimeError priorGateError = result.error;
        if (!DespawnQuestGatedActors(result, *session) || !StreamQuestGatedActors(result, *session))
        {
            ShowWarningFmt(
                "quest-gated placement pass failed; the request stands: session={}",
                sessionId);
            result.error = priorGateError;
        }
    }
    // The owned-quest derive precedes the marker pass, as it does on zone-in,
    // so a spawn hook never clears an ENpc icon the derive is about to set.
    if (refreshQuestEnpcs && luaRuntime_ != nullptr)
    {
        static_cast<void>(luaRuntime_->RefreshQuestEnpcs(*session));
        MergePendingClientSends(result, *session);
    }
    // This pass only decorates a request whose state changes already saved,
    // so its rejection must not become the request's error: ipc_client drops
    // backendSends and zone-in intents on any error. The warning is the
    // diagnosis that escapes - luaRuntimeStatus stays on this result, but the
    // stream aggregation carries it up only alongside an error.
    const MapRuntimeError priorError = result.error;
    static_cast<void>(DispatchActorSpawnHooks(result, *session, session->streamedActorIds));
    if (priorError == MapRuntimeError::None &&
        result.error == MapRuntimeError::LuaRuntimeFailed)
    {
        ShowWarningFmt(
            "lua: deferred actor onSpawn marker pass rejected an action; the request stands: "
            "session={} script=\"{}\" message=\"{}\"",
            sessionId,
            result.luaRuntimeStatus.scriptPath,
            result.luaRuntimeStatus.message);
        result.error = priorError;
    }
}

bool MapRuntime::AppendForcedInstanceActorSpawn(
    MapRuntimeResult&                  result,
    MapSession&                        session,
    const ZoneInDispatchRuntimeAction& action)
{
    if (action.force && FindActiveStarterContentArea(session, action.zoneId) != nullptr)
    {
        return true;
    }

    auto visibleSpawns = forcedInstanceActorSpawn_;
    std::erase_if(visibleSpawns, [&](const auto& definition)
                  {
                      const auto actor = allSaintsWakeActors_.find(definition.actorId);
                      return actor != allSaintsWakeActors_.end() && actor->second.privateViewerId != 0 &&
                             (!session.character || actor->second.privateViewerId != session.character->id);
                  });

    const std::optional<CharacterPosition> streamCenter = ZoneInSpawnStreamCenter(session);

    // No quest overlay here: one interleaved with the spawn blocks was the only difference between
    // a zone-in the client acknowledged and one it never did. Enables and graphics ride the
    // ZoneInComplete re-establish, which rehydrates every owned quest and re-broadcasts its ENpcs.
    return AppendScriptActorSpawnPackets(
               result.zoneInClientSends,
               result.error,
               session,
               action.zoneId,
               visibleSpawns,
               /*enpcRegistry=*/nullptr,
               streamCenter,
               kActorStreamRadiusYalms,
               /*isContinuousStream=*/false,
               luaRuntime_,
               SpawnActorLiveState{ nullptr, &gmActorPositionOverrides_, false }) &&
           AppendScriptActorSpawnPackets(
               result.zoneInClientSends,
               result.error,
               session,
               action.zoneId,
               gmActorSpawn_,
               /*enpcRegistry=*/nullptr,
               streamCenter,
               kActorStreamRadiusYalms,
               /*isContinuousStream=*/false,
               /*dolRuntime=*/nullptr,
               SpawnActorLiveState{ nullptr, &gmActorPositionOverrides_, false });
}

bool MapRuntime::AppendAmbientMobSpawn(
    MapRuntimeResult&                  result,
    MapSession&                        session,
    const ZoneInDispatchRuntimeAction& action)
{
    if (action.force && FindActiveStarterContentArea(session, action.zoneId) != nullptr)
    {
        return true;
    }

    // A private ambient roster is materialized lazily from the owning live
    // content area. This gives zone-in the same actor identity used by ticks,
    // and lets concurrent same-named instances receive disjoint actors.
    ReconcileAmbientMobSpawns(CurrentMillisecondsUtc());

    return AppendScriptActorSpawnPackets(
        result.zoneInClientSends,
        result.error,
        session,
        action.zoneId,
        ambientMobSpawn_,
        /*enpcRegistry=*/nullptr,
        ZoneInSpawnStreamCenter(session),
        kActorStreamRadiusYalms,
        /*isContinuousStream=*/false,
        /*dolRuntime=*/nullptr,
        SpawnActorLiveState{ &mobs_, nullptr, true });
}

bool MapRuntime::AppendCurrentContentAreaActorSpawn(
    MapRuntimeResult&                  result,
    MapSession&                        session,
    const ZoneInDispatchRuntimeAction& action)
{
    if (!action.force || !session.character.has_value())
    {
        return true;
    }

    const MapContentAreaState* currentContentArea =
        FindCurrentContentArea(session, action.zoneId);
    if (currentContentArea == nullptr)
    {
        return true;
    }

    const ZoneDefinition* zone = zoneRegistry_.GetZone(currentContentArea->parentZoneId);
    if (zone == nullptr)
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }

    for (const MapContentActorState& contentActor : currentContentArea->spawnedActors)
    {
        // Regional battle NPCs retain the existing private ambient spawn owner.
        if (currentContentArea->guildleveId != 0 && contentActor.isBattleNpc)
        {
            continue;
        }
        if (contentActor.isDefeated)
        {
            continue;
        }

        std::optional<ScriptActorSpawnDefinition> actor =
            MakeContentActorSpawnDefinition(
                *zone,
                *currentContentArea,
                contentActor,
                mobSpawnPoints_,
                LookupBattleNpcAppearance(contentActor.actorClassId));
        // An actor with no spawn record stays unshown, as the stream leaves it.
        if (!actor.has_value())
        {
            continue;
        }

        if (contentActor.isBattleNpc)
        {
            if (const CharacterAppearance* appearance =
                    LookupBattleNpcAppearance(contentActor.actorClassId))
            {
                actor->appearance = *appearance;
            }
            if (const MobState* mob = mobs_.Get(contentActor.actorId);
                mob != nullptr && mob->hpMax != 0U)
            {
                actor->hp            = static_cast<std::uint16_t>(mob->hp);
                actor->hpMax         = static_cast<std::uint16_t>(mob->hpMax);
                actor->mp            = static_cast<std::uint16_t>(mob->mp);
                actor->mpMax         = static_cast<std::uint16_t>(mob->mpMax);
                actor->level         = mob->level;
                actor->breakage      = BreakageByte(mob->statusEffects);
                actor->statusEffects = ClientStatusRows(mob->statusEffects);
            }
        }

        ScriptActorSpawnPlan plan = BuildScriptActorSpawnAndInitPlan(*actor);
        if (!plan.Succeeded())
        {
            result.error = MapRuntimeError::PacketBuildFailed;
            return false;
        }

        for (ScriptActorSpawnEntry& entry : plan.entries)
        {
            if (!entry.packet.has_value())
            {
                result.error = MapRuntimeError::PacketBuildFailed;
                return false;
            }

            result.zoneInClientSends.push_back(std::move(*entry.packet));
        }

        // Recorded so the continuous stream does not re-send this actor.
        session.streamedActorIds.push_back(contentActor.actorId);
    }

    if (StarterContentSpawnsBaseZoneStage(*currentContentArea))
    {
        for (const ScriptActorSpawnDefinition& stageActor : forcedInstanceActorSpawn_)
        {
            if (stageActor.zoneId != currentContentArea->parentZoneId ||
                stageActor.isPrivateArea ||
                !stageActor.privateAreaName.empty() ||
                !ActorQuestGateOpen(stageActor, session))
            {
                continue;
            }

            ScriptActorSpawnDefinition stageScenery = stageActor;
            stageScenery.eventConditions            = std::nullopt;
            ScriptActorSpawnPlan stagePlan          = BuildScriptActorSpawnAndInitPlan(stageScenery);
            if (!stagePlan.Succeeded())
            {
                result.error = MapRuntimeError::PacketBuildFailed;
                return false;
            }
            for (ScriptActorSpawnEntry& entry : stagePlan.entries)
            {
                if (!entry.packet.has_value())
                {
                    result.error = MapRuntimeError::PacketBuildFailed;
                    return false;
                }
                result.zoneInClientSends.push_back(std::move(*entry.packet));
            }
        }
    }

    return true;
}

// Degrades a missed zone-in content spawn to a late spawn: a session
// sitting in a content area keeps receiving that area's actors.
bool MapRuntime::StreamCurrentContentAreaActors(
    MapRuntimeResult& result,
    MapSession&       session)
{
    const MapContentAreaState* contentArea =
        FindCurrentContentArea(session, session.zoneId);
    if (contentArea == nullptr)
    {
        return true;
    }

    const ZoneDefinition* zone = zoneRegistry_.GetZone(contentArea->parentZoneId);
    if (zone == nullptr)
    {
        return true;
    }

    const std::size_t streamedActorIdsEntrySize = session.streamedActorIds.size();

    for (const MapContentActorState& contentActor : contentArea->spawnedActors)
    {
        // A duty member holds every live enemy of an in-place run at any distance,
        // which also restores them after a relog or a late party join.
        if (contentArea->inPlace && contentActor.isBattleNpc)
        {
            const MobState* liveMob = mobs_.Get(contentActor.actorId);
            if (liveMob == nullptr || liveMob->IsKO())
            {
                continue;
            }
        }
        if (contentActor.isDefeated ||
            std::find(
                session.streamedActorIds.begin(),
                session.streamedActorIds.end(),
                contentActor.actorId) != session.streamedActorIds.end())
        {
            continue;
        }

        // The mob row carries the live pose. The content row keeps the spawn pose.
        MapContentActorState liveActor = contentActor;
        const MobState*      mob       = mobs_.Get(contentActor.actorId);
        if (mob != nullptr)
        {
            liveActor.position = mob->position;
        }

        std::optional<ScriptActorSpawnDefinition> actor =
            MakeContentActorSpawnDefinition(
                *zone,
                *contentArea,
                liveActor,
                mobSpawnPoints_,
                LookupBattleNpcAppearance(liveActor.actorClassId));
        if (!actor.has_value())
        {
            continue;
        }

        if (contentActor.isBattleNpc)
        {
            if (const CharacterAppearance* appearance =
                    LookupBattleNpcAppearance(contentActor.actorClassId))
            {
                actor->appearance = *appearance;
            }
            if (mob != nullptr && mob->hpMax != 0)
            {
                actor->hp            = static_cast<std::uint16_t>(mob->hp);
                actor->hpMax         = static_cast<std::uint16_t>(mob->hpMax);
                actor->mp            = static_cast<std::uint16_t>(mob->mp);
                actor->mpMax         = static_cast<std::uint16_t>(mob->mpMax);
                actor->level         = mob->level;
                actor->breakage      = BreakageByte(mob->statusEffects);
                actor->statusEffects = ClientStatusRows(mob->statusEffects);
            }
        }

        ScriptActorSpawnPlan plan = BuildScriptActorSpawnAndInitPlan(*actor);
        if (!plan.Succeeded())
        {
            result.error = MapRuntimeError::PacketBuildFailed;
            return false;
        }

        for (ScriptActorSpawnEntry& entry : plan.entries)
        {
            if (!entry.packet.has_value())
            {
                result.error = MapRuntimeError::PacketBuildFailed;
                return false;
            }

            result.clientSends.push_back(std::move(*entry.packet));
        }

        session.streamedActorIds.push_back(contentActor.actorId);
    }

    // Private-area actors carry offer and section markers like any other script
    // actor, so the newly streamed tail gets the same onSpawn pass the public
    // stream runs.
    if (session.streamedActorIds.size() > streamedActorIdsEntrySize)
    {
        return DispatchActorSpawnHooks(
            result,
            session,
            std::span<const std::uint32_t>(session.streamedActorIds)
                .subspan(streamedActorIdsEntrySize));
    }

    return true;
}

bool MapRuntime::StreamNearbyZoneActors(
    MapRuntimeResult& result,
    MapSession&       session)
{
    if (!session.character.has_value())
    {
        return true;
    }

    // Before the private-area early return: those sessions never range-prune, so this
    // is the only pass that ends a deferred removal once the event ends.
    if (!DespawnQuestGatedActors(result, session))
    {
        return false;
    }

    if (session.character->currentPrivateArea.has_value())
    {
        const std::size_t                sendsBefore          = result.clientSends.size();
        const std::vector<std::uint32_t> streamedActorsBefore = session.streamedActorIds;
        const std::vector<std::uint32_t> streamedTruthActorsBefore =
            session.streamedTruthGatheringActorIds;
        std::vector<protocol::SubPacket> removals;
        removals.reserve(session.streamedTruthGatheringActorIds.size());
        for (const std::uint32_t actorId : session.streamedTruthGatheringActorIds)
        {
            const auto actor = std::find_if(
                forcedInstanceActorSpawn_.begin(), forcedInstanceActorSpawn_.end(), [actorId](const auto& candidate)
                {
                    return candidate.actorId == actorId;
                });
            std::optional<protocol::SubPacket> remove =
                protocol::map::BuildRemoveActorPacket(actorId);
            if (!remove.has_value() ||
                (actor != forcedInstanceActorSpawn_.end() &&
                 !AppendGatheringActorMarkerClear(removals, session.character->id, actorId, actor->actorClassId)))
            {
                result.error = MapRuntimeError::PacketBuildFailed;
                return false;
            }
            removals.push_back(std::move(*remove));
        }
        result.clientSends.insert(
            result.clientSends.end(),
            std::make_move_iterator(removals.begin()),
            std::make_move_iterator(removals.end()));
        for (const std::uint32_t actorId : session.streamedTruthGatheringActorIds)
        {
            std::erase(session.streamedActorIds, actorId);
        }
        session.streamedTruthGatheringActorIds.clear();
        if (!StreamCurrentContentAreaActors(result, session))
        {
            result.clientSends.resize(sendsBefore);
            session.streamedActorIds               = streamedActorsBefore;
            session.streamedTruthGatheringActorIds = streamedTruthActorsBefore;
            return false;
        }
        session.truthGatheringNodes.ClearReveal();
        return true;
    }

    const std::vector<std::uint32_t> streamedActorIdsBefore = session.streamedActorIds;
    const std::vector<std::uint32_t> streamedTruthActorIdsBefore =
        session.streamedTruthGatheringActorIds;
    const std::size_t sendsBefore = result.clientSends.size();

    auto visibleSpawns = forcedInstanceActorSpawn_;
    std::erase_if(visibleSpawns, [&](const auto& definition)
                  {
                      const auto actor = allSaintsWakeActors_.find(definition.actorId);
                      return actor != allSaintsWakeActors_.end() && actor->second.privateViewerId != 0 &&
                             (!session.character || actor->second.privateViewerId != session.character->id);
                  });

    const std::optional<CharacterPosition> streamCenter = session.character->position;

    const QuestEnpcRegistry* enpcRegistry = SessionQuestEnpcRegistry();

    if (!AppendScriptActorSpawnPackets(
            result.clientSends,
            result.error,
            session,
            session.zoneId,
            visibleSpawns,
            enpcRegistry,
            streamCenter,
            kActorStreamRadiusYalms,
            /*isContinuousStream=*/true,
            luaRuntime_,
            SpawnActorLiveState{ nullptr, &gmActorPositionOverrides_, false }) ||
        !AppendScriptActorSpawnPackets(
            result.clientSends,
            result.error,
            session,
            session.zoneId,
            gmActorSpawn_,
            enpcRegistry,
            streamCenter,
            kActorStreamRadiusYalms,
            /*isContinuousStream=*/true,
            /*dolRuntime=*/nullptr,
            SpawnActorLiveState{ nullptr, &gmActorPositionOverrides_, false }) ||
        !AppendScriptActorSpawnPackets(
            result.clientSends,
            result.error,
            session,
            session.zoneId,
            ambientMobSpawn_,
            enpcRegistry,
            streamCenter,
            kActorStreamRadiusYalms,
            /*isContinuousStream=*/true,
            /*dolRuntime=*/nullptr,
            SpawnActorLiveState{ &mobs_, nullptr, true }))
    {
        session.streamedActorIds               = streamedActorIdsBefore;
        session.streamedTruthGatheringActorIds = streamedTruthActorIdsBefore;
        result.clientSends.resize(sendsBefore);
        return false;
    }

    std::vector<std::uint32_t> partnerZoneIds;
    if (Movement().seamlessBoundaryRegistry_ != nullptr)
    {
        const ZoneDefinition* currentZone = zoneRegistry_.GetZone(session.zoneId);
        if (currentZone != nullptr)
        {
            for (const SeamlessBoundary& boundary : Movement().seamlessBoundaryRegistry_->Boundaries())
            {
                if (boundary.regionId != currentZone->regionId)
                {
                    continue;
                }

                std::uint32_t partnerZoneId = 0;
                if (boundary.zoneId1 == session.zoneId)
                {
                    partnerZoneId = boundary.zoneId2;
                }
                else if (boundary.zoneId2 == session.zoneId)
                {
                    partnerZoneId = boundary.zoneId1;
                }

                if (partnerZoneId != 0 &&
                    std::find(partnerZoneIds.begin(), partnerZoneIds.end(), partnerZoneId) ==
                        partnerZoneIds.end())
                {
                    partnerZoneIds.push_back(partnerZoneId);
                }
            }
        }
    }

    const auto& reveal = session.truthGatheringNodes.Reveal();
    for (auto it = session.streamedTruthGatheringActorIds.begin();
         it != session.streamedTruthGatheringActorIds.end();)
    {
        const std::uint32_t actorId = *it;
        const auto          actor   = std::find_if(
            forcedInstanceActorSpawn_.begin(), forcedInstanceActorSpawn_.end(), [actorId](const ScriptActorSpawnDefinition& candidate)
            {
                return candidate.actorId == actorId;
            });
        const bool inStream = actor != forcedInstanceActorSpawn_.end() && reveal && reveal->actorId == actorId &&
                              actor->zoneId == session.zoneId && ActorMatchesSessionPrivateArea(*actor, session) &&
                              session.truthGatheringNodes.IsRevealed(session.character->id, actor->zoneId, reveal->pointId);
        if (inStream)
        {
            ++it;
            continue;
        }
        std::optional<protocol::SubPacket> remove =
            protocol::map::BuildRemoveActorPacket(actorId);
        if (!remove.has_value() ||
            (actor != forcedInstanceActorSpawn_.end() &&
             !AppendGatheringActorMarkerClear(result.clientSends, session.character->id, actorId, actor->actorClassId)))
        {
            result.error                           = MapRuntimeError::PacketBuildFailed;
            session.streamedActorIds               = streamedActorIdsBefore;
            session.streamedTruthGatheringActorIds = streamedTruthActorIdsBefore;
            result.clientSends.resize(sendsBefore);
            return false;
        }
        result.clientSends.push_back(std::move(*remove));
        std::erase(session.streamedActorIds, actorId);
        it = session.streamedTruthGatheringActorIds.erase(it);
    }

    for (std::uint32_t partnerZoneId : partnerZoneIds)
    {
        if (!AppendScriptActorSpawnPackets(
                result.clientSends,
                result.error,
                session,
                partnerZoneId,
                visibleSpawns,
                enpcRegistry,
                streamCenter,
                kActorStreamRadiusYalms,
                /*isContinuousStream=*/true,
                luaRuntime_,
                SpawnActorLiveState{ nullptr, &gmActorPositionOverrides_, false }) ||
            !AppendScriptActorSpawnPackets(
                result.clientSends,
                result.error,
                session,
                partnerZoneId,
                gmActorSpawn_,
                enpcRegistry,
                streamCenter,
                kActorStreamRadiusYalms,
                /*isContinuousStream=*/true,
                /*dolRuntime=*/nullptr,
                SpawnActorLiveState{ nullptr, &gmActorPositionOverrides_, false }) ||
            !AppendScriptActorSpawnPackets(
                result.clientSends,
                result.error,
                session,
                partnerZoneId,
                ambientMobSpawn_,
                enpcRegistry,
                streamCenter,
                kActorStreamRadiusYalms,
                /*isContinuousStream=*/true,
                /*dolRuntime=*/nullptr,
                SpawnActorLiveState{ &mobs_, nullptr, true }))
        {
            session.streamedActorIds               = streamedActorIdsBefore;
            session.streamedTruthGatheringActorIds = streamedTruthActorIdsBefore;
            result.clientSends.resize(sendsBefore);
            return false;
        }
    }

    // Only ids streamed before this pass are candidates, so no actor is added and removed in one pass.
    if (!PruneOutOfRangeStreamedActors(result, session, streamedActorIdsBefore))
    {
        session.streamedActorIds               = streamedActorIdsBefore;
        session.streamedTruthGatheringActorIds = streamedTruthActorIdsBefore;
        result.clientSends.resize(sendsBefore);
        return false;
    }

    std::vector<std::uint32_t> newlyStreamedActorIds;
    for (const std::uint32_t actorId : session.streamedActorIds)
    {
        if (std::find(streamedActorIdsBefore.begin(), streamedActorIdsBefore.end(), actorId) ==
            streamedActorIdsBefore.end())
        {
            newlyStreamedActorIds.push_back(actorId);
        }
    }
    if (!newlyStreamedActorIds.empty())
    {
        if (!DispatchActorSpawnHooks(
                result,
                session,
                newlyStreamedActorIds))
        {
            session.streamedActorIds               = streamedActorIdsBefore;
            session.streamedTruthGatheringActorIds = streamedTruthActorIdsBefore;
            result.clientSends.resize(sendsBefore);
            return false;
        }
        // A respawned actor needs its indicator even when the amount is unchanged.
        for (const auto actorId : newlyStreamedActorIds)
        {
            if (mobs_.Get(actorId) != nullptr)
            {
                mobs_.GetOrCreate(actorId).enmityIndicators.erase(session.character->id);
            }
        }
    }

    // An in-place Guildleve's own actors stream beside the public zone's.
    if (!StreamCurrentContentAreaActors(result, session))
    {
        session.streamedActorIds               = streamedActorIdsBefore;
        session.streamedTruthGatheringActorIds = streamedTruthActorIdsBefore;
        result.clientSends.resize(sendsBefore);
        return false;
    }

    if (const auto& currentReveal = session.truthGatheringNodes.Reveal(); currentReveal &&
                                                                          !session.truthGatheringNodes.IsRevealed(session.character->id, session.zoneId, currentReveal->pointId))
    {
        session.truthGatheringNodes.ClearReveal();
    }
    return true;
}

bool MapRuntime::PruneOutOfRangeStreamedActors(
    MapRuntimeResult&                    result,
    MapSession&                          session,
    const std::span<const std::uint32_t> candidateActorIds)
{
    // An open event, a parked coroutine or a content group may still name any
    // streamed actor in a client call.
    if (!session.character.has_value() || session.character->currentPrivateArea.has_value() ||
        HasCurrentEvent(session) || session.eventCoroutineWait.has_value() ||
        session.backgroundCoroutineWait.has_value() || session.currentContentGroupId != 0)
    {
        return true;
    }

    const std::vector<std::uint32_t>  pinned = StreamPrunePinnedActorIds(session);
    std::unordered_set<std::uint32_t> candidates;
    for (const std::uint32_t actorId : session.streamedActorIds)
    {
        if (std::find(candidateActorIds.begin(), candidateActorIds.end(), actorId) != candidateActorIds.end() &&
            std::find(pinned.begin(), pinned.end(), actorId) == pinned.end())
        {
            candidates.insert(actorId);
        }
    }
    if (candidates.empty())
    {
        return true;
    }

    const std::unordered_map<std::uint32_t, ResolvedSpawnDefinition> definitions = ResolveSpawnDefinitions(
        session, candidates, forcedInstanceActorSpawn_, gmActorSpawn_, ambientMobSpawn_);

    const CharacterPosition&   center = session.character->position;
    std::vector<std::uint32_t> removedActorIds;
    for (const std::uint32_t actorId : session.streamedActorIds)
    {
        if (!candidates.contains(actorId))
        {
            continue;
        }

        const auto      found      = definitions.find(actorId);
        const auto*     definition = found != definitions.end() ? &found->second : nullptr;
        const MobState* mob        = mobs_.Get(actorId);
        if (definition != nullptr && HasStreamPinningPushTrigger(*definition->actor))
        {
            continue;
        }
        if (mob != nullptr &&
            (mob->currentAIState == MobAIState::Aggro || mob->currentAIState == MobAIState::Engaged ||
             mob->enmity.EnmityForEntity(session.character->id).has_value()))
        {
            continue;
        }

        // Matches the add pass: ambient rows use the live mob, script rows the Lua move override.
        const CharacterPosition* position = nullptr;
        if (definition == nullptr)
        {
            position = mob != nullptr ? &mob->position : nullptr;
        }
        else
        {
            position = &LiveSpawnActorPosition(
                actorId,
                definition->actor->position,
                definition->ambient ? mob : nullptr,
                definition->ambient ? nullptr : &gmActorPositionOverrides_);
        }
        if (position == nullptr ||
            DistanceSqXz(*position, center) <=
                kActorStreamRemovalRadiusYalms * kActorStreamRemovalRadiusYalms)
        {
            continue;
        }
        removedActorIds.push_back(actorId);
    }

    for (const std::uint32_t actorId : removedActorIds)
    {
        std::optional<protocol::SubPacket> remove     = protocol::map::BuildRemoveActorPacket(actorId);
        const auto                         definition = definitions.find(actorId);
        if (!remove.has_value() ||
            (definition != definitions.end() &&
             !AppendGatheringActorMarkerClear(result.clientSends, session.character->id, actorId, definition->second.actor->actorClassId)))
        {
            result.error = MapRuntimeError::PacketBuildFailed;
            return false;
        }
        result.clientSends.push_back(std::move(*remove));
        std::erase(session.streamedActorIds, actorId);
        std::erase(session.streamedTruthGatheringActorIds, actorId);
    }

    return true;
}

// Rebuilt wherever the set of spawned quest-gated actors changes:
// SetForcedInstanceActorSpawn and, in map_runtime_content.cpp,
// ApplyLuaWorldManagerDespawnActor (two sites).
void MapRuntime::RebuildQuestGateIndex()
{
    questGatedActorQuestIds_.clear();
    for (const ScriptActorSpawnDefinition& actor : forcedInstanceActorSpawn_)
    {
        if (!actor.requiredQuestIds.empty())
        {
            questGatedActorQuestIds_[actor.actorId] = actor.requiredQuestIds;
        }
    }
}

bool MapRuntime::IsQuestGateClosed(const MapSession& session, const std::uint32_t actorId) const
{
    const auto gated = questGatedActorQuestIds_.find(actorId);
    return gated != questGatedActorQuestIds_.end() && !SessionHoldsAnyScenarioQuest(session, gated->second);
}

// Removal waits on the same conditions as PruneOutOfRangeStreamedActors. The wait is a
// safety choice, not a retail-observed despawn timing.
bool MapRuntime::DespawnQuestGatedActors(MapRuntimeResult& result, MapSession& session)
{
    if (questGatedActorQuestIds_.empty() || !session.character.has_value() ||
        HasCurrentEvent(session) || session.eventCoroutineWait.has_value() ||
        session.backgroundCoroutineWait.has_value() || session.currentContentGroupId != 0)
    {
        return true;
    }

    const std::vector<std::uint32_t> pinned = StreamPrunePinnedActorIds(session);

    std::vector<std::uint32_t> despawned;
    for (const auto& [actorId, questIds] : questGatedActorQuestIds_)
    {
        if (std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), actorId) ==
                session.streamedActorIds.end() ||
            std::find(pinned.begin(), pinned.end(), actorId) != pinned.end() ||
            SessionHoldsAnyScenarioQuest(session, questIds))
        {
            continue;
        }
        despawned.push_back(actorId);
    }
    std::sort(despawned.begin(), despawned.end());

    std::vector<protocol::SubPacket> removals;
    removals.reserve(despawned.size());
    for (const std::uint32_t actorId : despawned)
    {
        std::optional<protocol::SubPacket> remove = protocol::map::BuildRemoveActorPacket(actorId);
        if (!remove.has_value())
        {
            result.error = MapRuntimeError::PacketBuildFailed;
            return false;
        }
        removals.push_back(std::move(*remove));
    }

    result.clientSends.insert(
        result.clientSends.end(),
        std::make_move_iterator(removals.begin()),
        std::make_move_iterator(removals.end()));
    for (const std::uint32_t actorId : despawned)
    {
        std::erase(session.streamedActorIds, actorId);
        std::erase(session.streamedTruthGatheringActorIds, actorId);
    }
    return true;
}

bool MapRuntime::StreamQuestGatedActors(MapRuntimeResult& result, MapSession& session)
{
    if (questGatedActorQuestIds_.empty() || !session.character.has_value())
    {
        return true;
    }

    std::vector<ScriptActorSpawnDefinition> opened;
    for (const ScriptActorSpawnDefinition& actor : forcedInstanceActorSpawn_)
    {
        if (!actor.requiredQuestIds.empty() && ActorQuestGateOpen(actor, session))
        {
            opened.push_back(actor);
        }
    }
    if (opened.empty())
    {
        return true;
    }

    const std::size_t                sendsBefore    = result.clientSends.size();
    const std::vector<std::uint32_t> streamedBefore = session.streamedActorIds;
    if (!AppendScriptActorSpawnPackets(
            result.clientSends,
            result.error,
            session,
            session.zoneId,
            opened,
            SessionQuestEnpcRegistry(),
            ZoneInSpawnStreamCenter(session),
            kActorStreamRadiusYalms,
            /*isContinuousStream=*/true,
            luaRuntime_,
            SpawnActorLiveState{ nullptr, &gmActorPositionOverrides_, false }))
    {
        result.clientSends.resize(sendsBefore);
        session.streamedActorIds = streamedBefore;
        return false;
    }
    return true;
}

bool MapRuntime::AppendSeamlessKeepListMassDelete(
    MapRuntimeResult& result,
    MapSession&       session,
    std::size_t       crossingSendBaseOffset)
{
    if (!session.character.has_value())
    {
        result.error = MapRuntimeError::MissingCharacter;
        return false;
    }

    const std::vector<std::uint32_t> keepIds = CollectSeamlessKeepActorIds(session);
    const auto                       isKept  = [&keepIds](const std::uint32_t actorId)
    {
        return std::binary_search(keepIds.begin(), keepIds.end(), actorId);
    };

    std::vector<protocol::SubPacket>& sends = result.clientSends;
    crossingSendBaseOffset                  = std::min(crossingSendBaseOffset, sends.size());
    std::vector<const protocol::SubPacket*> heldStatuses;
    std::unordered_set<std::uint32_t>       respawnedActorIds;
    for (std::size_t index = crossingSendBaseOffset; index < sends.size(); ++index)
    {
        const protocol::SubPacket& packet = sends[index];
        if (IsEventStatusOrQuestGraphicPacket(packet))
        {
            if (isKept(packet.header.sourceId))
            {
                heldStatuses.push_back(&packet);
            }
        }
        else if (IsPacketOpcode(packet, protocol::MapServerOpcode::AddActor))
        {
            respawnedActorIds.insert(packet.header.sourceId);
        }
    }

    std::vector<protocol::SubPacket> massDelete;
    if (!AppendKeepListMassDelete(massDelete, session.character->id, keepIds))
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }

    // No capture shows a mass delete over an actor holding statuses from before
    // SetMap. Kept actors not re-added here get theirs re-sent ahead of the
    // crossing's own, which still win.
    std::vector<protocol::SubPacket>  restoredStatuses;
    const QuestEnpcRegistry*          enpcRegistry = SessionQuestEnpcRegistry();
    std::unordered_set<std::uint32_t> restoreIds;
    for (const std::uint32_t actorId : session.streamedActorIds)
    {
        if (!respawnedActorIds.contains(actorId))
        {
            restoreIds.insert(actorId);
        }
    }
    const std::unordered_map<std::uint32_t, ResolvedSpawnDefinition> definitions = ResolveSpawnDefinitions(
        session, restoreIds, forcedInstanceActorSpawn_, gmActorSpawn_, ambientMobSpawn_);
    for (const std::uint32_t actorId : session.streamedActorIds)
    {
        const auto found = definitions.find(actorId);
        if (found == definitions.end())
        {
            continue;
        }
        const ScriptActorSpawnDefinition& actor = *found->second.actor;

        if (actor.eventConditions.has_value())
        {
            const auto                    enabled = GatheringActorInteractionEnable(luaRuntime_, session, actor, session.character->parameters.mainSkill, true);
            ActorEventConditionPacketPlan plan    = enabled ? BuildGatheringActorEventStatusPacketPlan(actor, *enabled)
                                                            : BuildActorEventStatusPacketPlan(actor.actorId, *actor.eventConditions);
            if (!plan.Succeeded())
            {
                result.error = MapRuntimeError::PacketBuildFailed;
                return false;
            }
            for (ActorEventConditionEntry& entry : plan.entries)
            {
                if (entry.packet.has_value())
                {
                    restoredStatuses.push_back(std::move(*entry.packet));
                }
            }
        }
        if (enpcRegistry != nullptr)
        {
            AppendQuestEnpcOverlayPackets(restoredStatuses, session, actor, *enpcRegistry);
        }
    }

    std::erase_if(
        restoredStatuses,
        [&heldStatuses](const protocol::SubPacket& restored)
        {
            return std::any_of(
                heldStatuses.begin(),
                heldStatuses.end(),
                [&restored](const protocol::SubPacket* held)
                {
                    return held->header.sourceId == restored.header.sourceId &&
                           held->GameOpcode() == restored.GameOpcode() && held->payload == restored.payload;
                });
        });

    // Retail sends no 0x0136 or 0x00E3 between SetMap and the mass delete, so the
    // crossing's statuses move behind 0x0007. Statuses for deleted actors drop.
    std::vector<protocol::SubPacket> crossingSends;
    std::vector<protocol::SubPacket> keptStatuses;
    for (std::size_t index = crossingSendBaseOffset; index < sends.size(); ++index)
    {
        protocol::SubPacket& packet = sends[index];
        if (!IsEventStatusOrQuestGraphicPacket(packet))
        {
            crossingSends.push_back(std::move(packet));
        }
        else if (isKept(packet.header.sourceId))
        {
            keptStatuses.push_back(std::move(packet));
        }
    }
    sends.resize(crossingSendBaseOffset);
    for (std::vector<protocol::SubPacket>* part : { &crossingSends, &massDelete, &restoredStatuses, &keptStatuses })
    {
        sends.insert(sends.end(), std::make_move_iterator(part->begin()), std::make_move_iterator(part->end()));
    }
    return true;
}

} // namespace bahamut::map
