#include "actor_status_update.h"
#include "actor_property.h"
#include "attribute_medicine.h"

#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x0177_set_actor_status.h"
#include "protocol/game/s2c/0x0179_set_actor_status_all.h"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace bahamut::map
{
namespace
{

inline constexpr std::string_view kStatusUpdateTarget = "charaWork/status";
using ActorStatusIds                                  = std::array<std::uint16_t, protocol::map::kSetActorStatusAllCount>;

[[nodiscard]] std::optional<protocol::SubPacket> buildStatusTimePacket(
    std::uint32_t actorId,
    std::uint16_t statusSlot,
    std::uint32_t shownTime,
    std::uint32_t timestamp)
{
    const std::string propertyName =
        std::string("charaWork.statusShownTime[") + std::to_string(statusSlot) + "]";
    const std::array<protocol::map::SetActorPropertyValue, 1> values = {
        protocol::map::MakeSetActorPropertyUInt32(PropertyId(propertyName), shownTime)
    };

    return protocol::map::BuildSetActorPropertyValuesPacket(
        actorId,
        kStatusUpdateTarget,
        values,
        false,
        false,
        timestamp);
}

[[nodiscard]] std::optional<ActorStatusIds> buildActorStatusIds(
    std::span<const CharacterStatusEffect> statusEffects)
{
    ActorStatusIds statusIds{};
    std::size_t    statusSlot = 0;
    for (const CharacterStatusEffect& effect : statusEffects)
    {
        if (!effect.ClientStatusId().has_value())
        {
            if (DecodeAttributeMedicineRow(effect).has_value())
            {
                continue;
            }
            return std::nullopt;
        }
        const std::optional<std::uint16_t> presentedId = effect.PresentedStatusId();
        if (presentedId.has_value())
        {
            if (statusSlot >= statusIds.size())
            {
                return std::nullopt;
            }
            statusIds[statusSlot++] = *presentedId;
        }
    }

    return statusIds;
}

} // namespace

bool ActorStatusUpdateEntry::HasPacket() const
{
    return packet.has_value();
}

bool ActorStatusUpdatePlan::Succeeded() const
{
    return error == ActorStatusUpdateError::None;
}

ActorStatusUpdatePlan BuildActorStatusUpdatePlan(
    std::uint32_t actorId,
    std::uint16_t statusSlot,
    std::uint16_t clientStatusId,
    std::uint32_t shownTime,
    std::uint32_t timestamp)
{
    ActorStatusUpdatePlan plan;

    if (statusSlot >= protocol::map::kSetActorStatusAllCount)
    {
        plan.error = ActorStatusUpdateError::InvalidStatusSlot;
        return plan;
    }

    std::optional<protocol::SubPacket> statusPacket =
        protocol::map::BuildSetActorStatusPacket(actorId, statusSlot, clientStatusId, timestamp);
    if (!statusPacket.has_value())
    {
        plan.error = ActorStatusUpdateError::PacketBuildFailed;
        return plan;
    }

    plan.entries.push_back({ ActorStatusUpdateEntryKind::StatusPacket, std::move(statusPacket) });

    std::optional<protocol::SubPacket> statusTimePacket =
        buildStatusTimePacket(actorId, statusSlot, shownTime, timestamp);
    if (!statusTimePacket.has_value())
    {
        plan.entries.clear();
        plan.error = ActorStatusUpdateError::PacketBuildFailed;
        return plan;
    }

    plan.entries.push_back({ ActorStatusUpdateEntryKind::StatusTimePropertyPacket, std::move(statusTimePacket) });
    return plan;
}

ActorStatusUpdatePlan BuildActorStatusReplacementPlan(
    std::uint32_t actorId,
    std::uint16_t statusSlot,
    std::uint16_t clientStatusId,
    std::uint32_t shownTime,
    std::uint32_t timestamp)
{
    ActorStatusUpdatePlan plan;

    if (statusSlot >= protocol::map::kSetActorStatusAllCount)
    {
        plan.error = ActorStatusUpdateError::InvalidStatusSlot;
        return plan;
    }

    std::optional<protocol::SubPacket> clearPacket =
        protocol::map::BuildSetActorStatusPacket(actorId, statusSlot, 0, timestamp);
    std::optional<protocol::SubPacket> statusPacket =
        protocol::map::BuildSetActorStatusPacket(actorId, statusSlot, clientStatusId, timestamp);
    std::optional<protocol::SubPacket> statusTimePacket =
        buildStatusTimePacket(actorId, statusSlot, shownTime, timestamp);
    if (!clearPacket.has_value() || !statusPacket.has_value() || !statusTimePacket.has_value())
    {
        plan.error = ActorStatusUpdateError::PacketBuildFailed;
        return plan;
    }

    plan.entries.push_back({ ActorStatusUpdateEntryKind::StatusClearPacket, std::move(clearPacket) });
    plan.entries.push_back({ ActorStatusUpdateEntryKind::StatusPacket, std::move(statusPacket) });
    plan.entries.push_back({ ActorStatusUpdateEntryKind::StatusTimePropertyPacket, std::move(statusTimePacket) });
    return plan;
}

std::optional<protocol::SubPacket> BuildActorStatusSnapshotPacket(
    std::uint32_t                          actorId,
    std::span<const CharacterStatusEffect> statusEffects,
    std::uint32_t                          timestamp)
{
    std::optional<ActorStatusIds> statusIds = buildActorStatusIds(statusEffects);
    if (!statusIds.has_value())
    {
        return std::nullopt;
    }

    return protocol::map::BuildSetActorStatusAllPacket(
        actorId,
        std::span<const std::uint16_t>(*statusIds),
        timestamp);
}

} // namespace bahamut::map
