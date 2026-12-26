#include "map_runtime.h"

#include "map_runtime_internal.h"
#include "map_runtime_social.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <utility>

namespace bahamut::map
{

using runtime_detail::ForgetSummonedRetainer;

void MapRuntime::SetRetainerRuntime(const ScriptActorLookup& scriptActorLookup)
{
    scriptActorLookup_ = &scriptActorLookup;
}

bool MapRuntime::HasRetainerScriptActorLookup() const noexcept
{
    return scriptActorLookup_ != nullptr;
}

EventRuntimeResult MapRuntime::SpawnRetainer(
    std::uint32_t                 sessionId,
    const ScriptActorLookupEntry& bellActor,
    std::uint32_t                 retainerIndex)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (bellActor.actorId == 0)
    {
        result.error = EventRuntimeError::MissingEventTarget;
        return result;
    }

    const MapPlayer* player = players_.GetPlayer(sessionId);
    if (player == nullptr)
    {
        result.error               = EventRuntimeError::PlayerRegistryFailed;
        result.playerRegistryError = PlayerRegistryError::MissingPlayer;
        return result;
    }

    if (bellActor.spawn.zoneId != player->zoneId)
    {
        result.error                  = EventRuntimeError::RetainerPlacementFailed;
        result.retainerPlacementError = RetainerMeetingPlacementError::BellZoneMismatch;
        return result;
    }

    RetainerLoadResult retainer =
        LoadPlayerRetainer(session->character->id, retainerIndex);
    result.retainerRepositoryError = retainer.error;
    if (!retainer.Succeeded())
    {
        result.error = EventRuntimeError::RetainerRepositoryFailed;
        return result;
    }

    RetainerMeetingPlacementResult placement =
        BuildRetainerMeetingPlacement(player->position, bellActor.spawn.position);
    result.retainerPlacementError = placement.error;
    if (!placement.Succeeded())
    {
        result.error = EventRuntimeError::RetainerPlacementFailed;
        return result;
    }

    const std::uint32_t  retainerActorId = MakeNpcActorId(player->zoneId, 0);
    RetainerMeetingCache cache =
        BuildRetainerMeetingCache(
            player->actorId,
            session->character->name,
            retainerActorId,
            retainer.retainer->name,
            player->zoneId);

    EventRuntimeResult roster =
        Social().SendGroupRoster(
            sessionId,
            player->actorId,
            cache.state.locationCode,
            cache.state.sequenceId,
            cache.group,
            cache.members);
    if (!roster.Succeeded())
    {
        result.error = roster.error;
        return result;
    }

    RetainerMeetingRetainerState retainerState;
    retainerState.retainerId          = retainer.retainer->id;
    retainerState.ownerCharacterId    = session->character->id;
    retainerState.actorId             = retainerActorId;
    retainerState.actorClassId        = retainer.retainer->actorClassId;
    retainerState.customDisplayName   = retainer.retainer->name;
    retainerState.actorClassPath      = retainer.retainer->actorClassPath;
    retainerState.displayNameId       = retainer.retainer->displayNameId;
    retainerState.propertyFlags       = retainer.retainer->propertyFlags;
    retainerState.eventConditionsJson = retainer.retainer->eventConditionsJson;
    retainerState.pushCommand         = retainer.retainer->pushCommand;
    retainerState.pushCommandSub      = retainer.retainer->pushCommandSub;
    retainerState.pushCommandPriority = retainer.retainer->pushCommandPriority;
    retainerState.modelId             = retainer.retainer->modelId;
    retainerState.appearanceIds       = retainer.retainer->appearanceIds;
    retainerState.position            = placement.position;
    retainerState.bellActorId         = bellActor.actorId;

    // Present the meeting group, then the retainer actor, before
    // the menu event call.
    RetainerActorSpawnResult presentation =
        BuildRetainerActorSpawnPackets(retainerState);
    result.retainerPresentationError = presentation.error;
    if (!presentation.Succeeded())
    {
        result.error = EventRuntimeError::RetainerPresentationFailed;
        return result;
    }

    // One summoned retainer per character: the earlier one leaves first.
    EventRuntimeResult previous = DespawnRetainer(sessionId);
    if (!previous.Succeeded())
    {
        result.error = previous.error;
        return result;
    }

    session->currentSpawnedRetainer      = std::move(retainerState);
    session->currentRetainerMeetingGroup = cache.state;
    session->sentRetainerSpawn           = true;
    result.clientSends                   = std::move(previous.clientSends);
    for (protocol::SubPacket& packet : roster.clientSends)
    {
        result.clientSends.push_back(std::move(packet));
    }
    for (protocol::SubPacket& packet : presentation.packets)
    {
        result.clientSends.push_back(std::move(packet));
    }
    // After the spawn's 0x00CC, which opens the actor's rebuild gate.
    if (auto star = RetainerSearchStar(*session))
    {
        result.clientSends.push_back(std::move(*star));
    }

    return result;
}

EventRuntimeResult MapRuntime::DespawnRetainer(std::uint32_t sessionId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (!session->currentSpawnedRetainer.has_value())
    {
        return result;
    }

    const std::uint64_t                groupId = session->currentRetainerMeetingGroup.has_value()
                                                     ? session->currentRetainerMeetingGroup->groupId
                                                     : kRetainerMeetingRelationGroupId;
    std::optional<protocol::SubPacket> deleteGroup =
        BuildRetainerMeetingDeletePacket(session->character->id, groupId);
    if (!deleteGroup.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    // Remove the meeting group before the retainer actor to preserve
    // the meeting lifecycle's teardown order.
    std::optional<protocol::SubPacket> removeActor;
    if (session->sentRetainerSpawn)
    {
        removeActor = protocol::map::BuildRemoveActorPacket(
            session->currentSpawnedRetainer->actorId);
        if (!removeActor.has_value())
        {
            result.error = EventRuntimeError::PacketBuildFailed;
            return result;
        }
    }

    session->currentSpawnedRetainer.reset();
    session->currentRetainerMeetingGroup.reset();
    session->sentRetainerSpawn = false;
    result.clientSends.push_back(std::move(*deleteGroup));
    if (removeActor.has_value())
    {
        result.clientSends.push_back(std::move(*removeActor));
    }

    return result;
}

EventRuntimeResult MapRuntime::DespawnSummonedRetainer(MapSession& session, bool sendDespawn)
{
    EventRuntimeResult result;
    if (!session.currentSpawnedRetainer.has_value())
    {
        return result;
    }
    const std::uint32_t retainerActorId = session.currentSpawnedRetainer->actorId;
    const auto          ownsWait        = [retainerActorId](const std::optional<MapEventCoroutineWait>& wait)
    {
        return wait.has_value() &&
               (wait->actorId == retainerActorId || wait->eventOwner == retainerActorId || wait->eventTriggerActor == retainerActorId ||
                (wait->expectedEventStart.has_value() && wait->expectedEventStart->eventOwner == retainerActorId));
    };

    // The client's event lock opens only with an EndEvent, so end the event
    // the normal way before the actor goes.
    if (HasCurrentEvent(session) && (session.currentEventOwner == retainerActorId || session.currentEventTriggerActor == retainerActorId))
    {
        EventRuntimeResult ended = EndCurrentEvent(session.sessionId);
        for (protocol::SubPacket& packet : ended.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
    }
    if (ownsWait(session.eventCoroutineWait))
    {
        ClearLuaEventCoroutineWait(session, MapCoroutineWaitSlot::Foreground, "retainer-despawned");
    }
    if (ownsWait(session.backgroundCoroutineWait))
    {
        ClearLuaEventCoroutineWait(session, MapCoroutineWaitSlot::Background, "retainer-despawned");
    }

    if (sendDespawn)
    {
        EventRuntimeResult gone = DespawnRetainer(session.sessionId);
        for (protocol::SubPacket& packet : gone.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
    }
    ForgetSummonedRetainer(session);
    const auto drop = [retainerActorId](std::uint32_t& reference, std::uint32_t cleared)
    {
        if (reference == retainerActorId)
        {
            reference = cleared;
        }
    };
    drop(session.currentTarget, kInvalidActorId);
    drop(session.attackTarget, 0xE0000000U);
    drop(session.currentLockedTarget, kInvalidActorId);
    drop(session.lastEventUpdateTriggerActor, 0);
    drop(session.lastEventUpdateEventOwner, 0);
    if (session.currentEventOwner == retainerActorId || session.currentEventTriggerActor == retainerActorId)
    {
        ClearCurrentEvent(session);
    }
    return result;
}

bool MapRuntime::ApplyLuaSpawnRetainer(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (scriptActorLookup_ == nullptr)
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action SpawnRetainer");
        return false;
    }

    const ScriptActorLookupEntry* bellActor =
        scriptActorLookup_->FindByActorId(action.actorId);
    if (bellActor == nullptr)
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action SpawnRetainer");
        return false;
    }

    return AppendLuaActionResult(
        result,
        status,
        SpawnRetainer(
            status.sessionId,
            *bellActor,
            action.retainerIndex),
        "SpawnRetainer");
}

namespace runtime_detail
{

// A transfer replaces every actor the client holds, so arriving in a new zone or
// content area forgets the summoned retainer without sending a despawn.
void ForgetSummonedRetainer(MapSession& session)
{
    session.currentSpawnedRetainer.reset();
    session.currentRetainerMeetingGroup.reset();
    session.sentRetainerSpawn = false;
}

} // namespace runtime_detail

} // namespace bahamut::map
