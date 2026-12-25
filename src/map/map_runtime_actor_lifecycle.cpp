#include "map_runtime.h"
#include "map_runtime_internal.h"
#include "mob/monster_speeds.h"

#include "protocol/game/s2c/0x0007_delete_all_actors.h"
#include "protocol/game/s2c/0x000f_unknown_0xf.h"
#include "protocol/game/s2c/0x00ca_add_actor.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/game/s2c/0x00cc_actor_instantiate.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x00cf_move_actor_to_position.h"
#include "protocol/game/s2c/0x00e5_start_countdown.h"
#include "protocol/game/s2c/0x0132_unknown_0x132.h"
#include "protocol/game/s2c/0x017b_change_shadow_actor_flag.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <utility>

namespace bahamut::map
{

EventRuntimeResult MapRuntime::AddActor(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint8_t  value)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildAddActorPacket(actorId, value);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::RemoveActor(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildRemoveActorPacket(actorId);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::ActorInstantiate(
    std::uint32_t                 sessionId,
    std::uint32_t                 actorId,
    std::string_view              objectName,
    std::string_view              className,
    std::span<const std::uint8_t> encodedInitParams)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        encodedInitParams.empty()
            ? protocol::map::BuildActorInstantiatePacket(actorId, objectName, className)
            : protocol::map::BuildActorInstantiatePacket(
                  actorId,
                  objectName,
                  className,
                  encodedInitParams);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::Unknown0xF(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildUnknown0xFPacket(actorId);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::Unknown0x132(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::uint16_t    number,
    std::string_view function)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildUnknown0x132Packet(actorId, number, function);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetActorIsZoning(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    bool          isDimmed)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildChangeShadowActorFlagPacket(actorId, isDimmed);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetActorPosition(
    std::uint32_t     sessionId,
    std::uint32_t     actorId,
    std::uint32_t     positionActorId,
    CharacterPosition position,
    std::uint16_t     spawnType,
    bool              isZoningPlayer)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPositionPacket(
            actorId,
            positionActorId,
            static_cast<float>(position.x),
            static_cast<float>(position.y),
            static_cast<float>(position.z),
            static_cast<float>(position.rotation),
            spawnType,
            isZoningPlayer);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::MoveActorToPosition(
    std::uint32_t     sessionId,
    std::uint32_t     actorId,
    CharacterPosition position,
    std::uint16_t     moveState)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildMoveActorToPositionPacket(
            actorId,
            static_cast<float>(position.x),
            static_cast<float>(position.y),
            static_cast<float>(position.z),
            static_cast<float>(position.rotation),
            moveState,
            0,
            mobs_.Get(actorId) ? ResolveActorHoverHeight(mobs_.Get(actorId)->classId, actorId) : 0.0F);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::StartCountdown(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::uint8_t     countdownLength,
    std::uint64_t    syncTime,
    std::string_view message)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildStartCountdownPacket(
            actorId,
            countdownLength,
            syncTime,
            message);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::DeleteAllActors(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildDeleteAllActorsPacket(actorId);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

bool MapRuntime::ApplyCountdown(
    MapRuntimeResult&              result,
    const MapPacketProcessorEvent& event)
{
    if (event.action != MapSessionAction::CountdownRequested)
    {
        return true;
    }

    MapSession* session = sessions_.GetSession(event.sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    if (!players_.Contains(event.sessionId))
    {
        return true;
    }

    PlayerRegistryResult playerResult = players_.UpdatePlayerCountdown(*session);
    if (!playerResult.Succeeded())
    {
        result.playerRegistryError = playerResult.error;
        result.error               = MapRuntimeError::PlayerRegistryFailed;
        return false;
    }

    if (!session->character.has_value() || !session->currentParty.has_value())
    {
        return true;
    }

    // Party members in the requester's zone and visibility scope see the
    // countdown. The packet keeps the requester's actor id.
    const std::uint32_t     requesterActorId = session->character->id;
    const MapBroadcastScope scope            = SessionBroadcastScope(*session);
    for (const std::uint32_t memberActorId : session->currentParty->memberActorIds)
    {
        if (memberActorId == requesterActorId)
        {
            continue;
        }
        const MapSession* member = sessions_.FindSessionByCharacterId(memberActorId);
        // A link-dead member would see a stale countdown after recovery.
        if (member == nullptr || member->sessionId == session->sessionId || member->isLinkDead ||
            member->character->currentZoneId != session->character->currentZoneId ||
            !ReceivesBroadcastScope(member->sessionId, scope))
        {
            continue;
        }
        std::optional<protocol::SubPacket> packet =
            protocol::map::BuildStartCountdownPacket(
                requesterActorId,
                session->countdownLength,
                session->countdownSyncTime,
                session->countdownText);
        if (!packet.has_value())
        {
            result.error = MapRuntimeError::PacketBuildFailed;
            return false;
        }
        AppendPendingSessionSends(member->sessionId, { std::move(*packet) });
    }

    return true;
}

} // namespace bahamut::map
