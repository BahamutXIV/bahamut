#include "battle/combat_status.h"
#include "map_session_container.h"
#include "session_lifecycle.h"

#include "data/enums/status_effect.h"
#include "protocol/game/c2s/0x0007_zone_in_complete.h"
#include "protocol/game/c2s/0x00ca_position_update.h"
#include "protocol/game/c2s/0x00cc_lock_target.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "protocol/game/c2s/0x00ce_unknown_0xce.h"
#include "protocol/game/c2s/0x00cf_countdown_request.h"
#include "protocol/game/s2c/0x00d3_set_actor_target_animated.h"
#include "protocol/game/s2c/0x00e5_start_countdown.h"
#include "session/session_handler_common.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <utility>

namespace bahamut::map
{

using session_detail::makeInvalidPacketPlan;

MapSessionPlan MapSessionContainer::ApplyZoneInComplete(const protocol::SubPacket& subPacket)
{
    protocol::map::ZoneInCompletePacketParseResult parsed =
        protocol::map::ParseZoneInCompletePacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    MapSessionPlan plan;
    plan.zoneId = found->second.zoneId;
    if (parsed.packet->arrivalValue != protocol::map::kZoneInArrivalEndRecord)
    {
        plan.action = MapSessionAction::ZoneInStageReported;
        return plan;
    }

    found->second.zoneInComplete          = true;
    found->second.zoneInCompleteTimestamp = parsed.packet->timestamp;
    found->second.zoneInArrivalValue      = parsed.packet->arrivalValue;

    plan.action = MapSessionAction::ZoneInComplete;
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyPositionUpdate(const protocol::SubPacket& subPacket)
{
    protocol::map::UpdatePlayerPositionPacketParseResult parsed =
        protocol::map::ParseUpdatePlayerPositionPacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    if (!found->second.character.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }

    MapSessionPlan plan;
    plan.action = MapSessionAction::PositionUpdated;
    plan.zoneId = found->second.zoneId;

    const auto nowMillis = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                          std::chrono::system_clock::now().time_since_epoch())
                                                          .count());
    // Authoritative scripted warps have their own native owner and never pass
    // through this client input.
    const PlayerMovementLock movementLock = PlayerMovementLockFor(found->second.statusEffects, nowMillis);
    if (movementLock == PlayerMovementLock::Full)
    {
        return plan;
    }

    if (found->second.updatesLocked)
    {
        return plan;
    }

    // Before a later arrival is acknowledged, client samples still describe the source zone.
    if (found->second.pendingZoneIn.has_value() && found->second.zoneInArrivalCount > 1)
    {
        return plan;
    }

    if (found->second.pendingReposition.has_value())
    {
        const MapSessionPendingReposition& pending = *found->second.pendingReposition;
        if (found->second.zoneId == pending.zoneId && nowMillis < pending.expiresAtMillis)
        {
            const double sourceDx                   = static_cast<double>(parsed.packet->x) - pending.sourceX;
            const double sourceDy                   = static_cast<double>(parsed.packet->y) - pending.sourceY;
            const double sourceDz                   = static_cast<double>(parsed.packet->z) - pending.sourceZ;
            const double destinationDx              = static_cast<double>(parsed.packet->x) - pending.destinationX;
            const double destinationDy              = static_cast<double>(parsed.packet->y) - pending.destinationY;
            const double destinationDz              = static_cast<double>(parsed.packet->z) - pending.destinationZ;
            const double sourceDistanceSquared      = sourceDx * sourceDx + sourceDy * sourceDy + sourceDz * sourceDz;
            const double destinationDistanceSquared = destinationDx * destinationDx + destinationDy * destinationDy + destinationDz * destinationDz;
            if (sourceDistanceSquared <= destinationDistanceSquared)
            {
                plan.action = MapSessionAction::PositionRejected;
                return plan;
            }
        }
        found->second.pendingReposition.reset();
    }

    found->second.positionUpdateTimestamp = parsed.packet->timestamp;
    found->second.moveState               = parsed.packet->moveState;
    if (movementLock == PlayerMovementLock::None)
    {
        if (found->second.character->position.x != parsed.packet->x ||
            found->second.character->position.y != parsed.packet->y ||
            found->second.character->position.z != parsed.packet->z)
        {
            found->second.naturalRecoveryMoved = true;
        }
        found->second.character->position.x = parsed.packet->x;
        found->second.character->position.y = parsed.packet->y;
        found->second.character->position.z = parsed.packet->z;
    }
    found->second.character->position.rotation = parsed.packet->rotation;
    return plan;
}

MapSessionPlan MapSessionContainer::ApplySetTarget(const protocol::SubPacket& subPacket)
{
    protocol::map::SetTargetPacketParseResult parsed =
        protocol::map::ParseSetTargetPacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    if (!found->second.character.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }

    // The second u32 is the client's lock-on slot, not an auto-attack
    // toggle: a passive client fills it too. Auto-attack follows the weapon
    // draw; MapRuntime::ApplyTargetState retargets a drawn player.
    found->second.currentTarget = parsed.packet->actorId;

    MapSessionPlan plan;
    plan.action = MapSessionAction::TargetSet;
    plan.zoneId = found->second.zoneId;

    std::optional<protocol::SubPacket> targetConfirm =
        // Every target selection needs this echo for the client to update lock-on state.
        protocol::map::BuildSetActorTargetAnimatedPacket(
            found->second.character->id,
            parsed.packet->actorId);
    if (!targetConfirm.has_value())
    {
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }

    plan.clientSends.push_back(std::move(*targetConfirm));
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyLockTarget(const protocol::SubPacket& subPacket)
{
    protocol::map::LockTargetPacketParseResult parsed =
        protocol::map::ParseLockTargetPacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    if (!found->second.character.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }

    found->second.currentLockedTarget = parsed.packet->actorId;
    found->second.lockTargetOtherVal  = parsed.packet->otherVal;

    MapSessionPlan plan;
    plan.action = MapSessionAction::TargetLocked;
    plan.zoneId = found->second.zoneId;
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyUnknown0xCE(const protocol::SubPacket& subPacket)
{
    protocol::map::Unknown0xCECommandPacketParseResult parsed =
        protocol::map::ParseUnknown0xCECommandPacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    ++found->second.unknown0xCECount;
    found->second.lastUnknown0xCEScene = std::move(parsed.packet->sceneName);
    const auto& session                = found->second;
    found->second.lastSceneNotice      = MapSceneNotice{
        parsed.packet->lifecycleSelector, session.lastUnknown0xCEScene, std::move(parsed.packet->operands), session.unknown0xCECount, session.registrationGeneration, session.currentEventOwner, session.currentEventType, session.currentEventName
    };

    MapSessionPlan plan;
    plan.action = MapSessionAction::Unknown0xCEReceived;
    plan.zoneId = found->second.zoneId;
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyCountdownRequest(const protocol::SubPacket& subPacket)
{
    protocol::map::CountdownRequestPacketParseResult parsed =
        protocol::map::ParseCountdownRequestPacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    if (!found->second.character.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }

    found->second.countdownLength   = parsed.packet->countdownLength;
    found->second.countdownSyncTime = parsed.packet->syncTime;
    found->second.countdownText     = parsed.packet->text;

    std::optional<protocol::SubPacket> countdown =
        protocol::map::BuildStartCountdownPacket(
            found->second.character->id,
            parsed.packet->countdownLength,
            parsed.packet->syncTime,
            parsed.packet->text);
    if (!countdown.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }

    MapSessionPlan plan;
    plan.action = MapSessionAction::CountdownRequested;
    plan.zoneId = found->second.zoneId;
    plan.clientSends.push_back(std::move(*countdown));
    return plan;
}

} // namespace bahamut::map
