#include "same_zone_move.h"

#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x00e2_unknown_0xe2.h"
#include "session_lifecycle.h"

#include <chrono>
#include <optional>
#include <utility>

namespace bahamut::map
{
namespace
{

inline constexpr std::uint32_t kSameZoneMoveTeleportActorIdField = 0xFFFFFFFF;

[[nodiscard]] SameZoneMoveEntry MakeEntry(SameZoneMoveEntryKind kind)
{
    return { kind, std::nullopt };
}

[[nodiscard]] SameZoneMoveEntry makePacketEntry(
    SameZoneMoveEntryKind              kind,
    std::optional<protocol::SubPacket> packet)
{
    return { kind, std::move(packet) };
}

[[nodiscard]] bool addPacketEntry(
    SameZoneMovePlan&                  plan,
    SameZoneMoveEntryKind              kind,
    std::optional<protocol::SubPacket> packet)
{
    if (!packet.has_value())
    {
        plan.entries.clear();
        plan.error = SameZoneMoveError::PacketBuildFailed;
        return false;
    }

    plan.entries.push_back(makePacketEntry(kind, std::move(packet)));
    return true;
}

[[nodiscard]] std::uint32_t activeZoneId(const MapSession& session)
{
    if (session.zoneId != 0)
    {
        return session.zoneId;
    }

    return session.character.has_value()
               ? session.character->currentZoneId
               : 0;
}

[[nodiscard]] SameZoneMoveApplyResult validateSameZoneMovePlan(
    const MapSession&       session,
    const SameZoneMovePlan& plan)
{
    if (!plan.Succeeded())
    {
        return { SameZoneMoveApplyError::FailedPlan };
    }

    if (session.sessionId != plan.sessionId)
    {
        return { SameZoneMoveApplyError::SessionMismatch };
    }

    if (!session.character.has_value())
    {
        return { SameZoneMoveApplyError::MissingCharacter };
    }

    if (session.character->id != plan.actorId)
    {
        return { SameZoneMoveApplyError::CharacterMismatch };
    }

    if (activeZoneId(session) != plan.zoneId || session.character->currentZoneId != plan.zoneId)
    {
        return { SameZoneMoveApplyError::ZoneMismatch };
    }

    return {};
}

void applySameZoneMoveEntry(
    MapSession&              session,
    const SameZoneMovePlan&  plan,
    const SameZoneMoveEntry& entry)
{
    switch (entry.kind)
    {
        case SameZoneMoveEntryKind::LockUpdates:
            session.updatesLocked = true;
            break;
        case SameZoneMoveEntryKind::Unknown0xE2Packet:
            break;
        case SameZoneMoveEntryKind::SetActorPositionPacket:
        {
            const CharacterPosition& source = session.character->position;
            if (source.x != plan.position.x || source.y != plan.position.y || source.z != plan.position.z)
            {
                const auto nowMillis = static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch())
                        .count());
                session.pendingReposition = MapSessionPendingReposition{
                    plan.zoneId,
                    source.x,
                    source.y,
                    source.z,
                    plan.position.x,
                    plan.position.y,
                    plan.position.z,
                    nowMillis + kSameZoneMoveStaleSampleWindowMillis
                };
            }
            else
            {
                session.pendingReposition.reset();
            }
            session.zoneId                   = plan.zoneId;
            session.character->currentZoneId = plan.zoneId;
            session.character->position      = plan.position;
            session.seamlessHasLastSample    = false;
            break;
        }
        case SameZoneMoveEntryKind::UnlockUpdates:
            session.updatesLocked = false;
            ++session.updatesUnlockCount;
            break;
        case SameZoneMoveEntryKind::SendInstanceUpdate:
            ++session.instanceUpdateCount;
            session.lastInstanceUpdateForced = false;
            break;
    }
}

} // namespace

bool SameZoneMoveEntry::HasPacket() const
{
    return packet.has_value();
}

bool SameZoneMovePlan::Succeeded() const
{
    return error == SameZoneMoveError::None;
}

bool SameZoneMoveApplyResult::Succeeded() const
{
    return error == SameZoneMoveApplyError::None;
}

SameZoneMovePlan PlanSameZoneMove(
    const MapSession& session,
    CharacterPosition position,
    std::uint16_t     spawnType)
{
    SameZoneMovePlan plan;
    plan.sessionId = session.sessionId;
    plan.spawnType = spawnType;
    plan.position  = position;

    if (!session.character.has_value())
    {
        plan.error = SameZoneMoveError::MissingCharacter;
        return plan;
    }

    if (session.sessionId != session.character->id)
    {
        plan.error = SameZoneMoveError::SessionMismatch;
        return plan;
    }

    plan.actorId = session.character->id;
    plan.zoneId  = activeZoneId(session);

    if (plan.zoneId == 0 || plan.zoneId != session.character->currentZoneId)
    {
        plan.error = SameZoneMoveError::ZoneMismatch;
        return plan;
    }

    plan.entries.push_back(MakeEntry(SameZoneMoveEntryKind::LockUpdates));
    if (!addPacketEntry(
            plan,
            SameZoneMoveEntryKind::Unknown0xE2Packet,
            protocol::map::BuildUnknown0xE2Packet(
                plan.actorId,
                kSameZoneMoveControlValue)))
    {
        return plan;
    }

    if (!addPacketEntry(
            plan,
            SameZoneMoveEntryKind::SetActorPositionPacket,
            protocol::map::BuildSetActorPositionPacket(
                plan.actorId,
                kSameZoneMoveTeleportActorIdField,
                static_cast<float>(plan.position.x),
                static_cast<float>(plan.position.y),
                static_cast<float>(plan.position.z),
                static_cast<float>(plan.position.rotation),
                plan.spawnType,
                false)))
    {
        return plan;
    }

    plan.entries.push_back(MakeEntry(SameZoneMoveEntryKind::UnlockUpdates));
    plan.entries.push_back(MakeEntry(SameZoneMoveEntryKind::SendInstanceUpdate));
    return plan;
}

SameZoneMoveApplyResult ApplySameZoneMovePlan(
    MapSession&             session,
    const SameZoneMovePlan& plan)
{
    SameZoneMoveApplyResult validation = validateSameZoneMovePlan(session, plan);
    if (!validation.Succeeded())
    {
        return validation;
    }

    for (const SameZoneMoveEntry& entry : plan.entries)
    {
        applySameZoneMoveEntry(session, plan, entry);
    }

    return {};
}

SameZoneMoveApplyResult ApplySameZoneMovePlan(
    MapSession&             session,
    PlayerRegistry&         players,
    const SameZoneMovePlan& plan)
{
    SameZoneMoveApplyResult result = ApplySameZoneMovePlan(session, plan);
    if (!result.Succeeded())
    {
        return result;
    }

    if (!players.Contains(session.sessionId))
    {
        return result;
    }

    PlayerRegistryResult playerResult = players.UpdatePlayerPosition(session);
    if (!playerResult.Succeeded())
    {
        result.error               = SameZoneMoveApplyError::PlayerRegistryFailed;
        result.playerRegistryError = playerResult.error;
        return result;
    }

    return result;
}

} // namespace bahamut::map
