#pragma once

#include "character_state.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::map
{

enum class ActorStatusUpdateError
{
    None,
    InvalidStatusSlot,
    PacketBuildFailed
};

enum class ActorStatusUpdateEntryKind
{
    StatusPacket,
    StatusClearPacket,
    StatusTimePropertyPacket
};

struct ActorStatusUpdateEntry
{
    ActorStatusUpdateEntryKind         kind = ActorStatusUpdateEntryKind::StatusPacket;
    std::optional<protocol::SubPacket> packet;

    [[nodiscard]] bool HasPacket() const;
};

struct ActorStatusUpdatePlan
{
    ActorStatusUpdateError              error = ActorStatusUpdateError::None;
    std::vector<ActorStatusUpdateEntry> entries;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ActorStatusUpdatePlan BuildActorStatusUpdatePlan(
    std::uint32_t actorId,
    std::uint16_t statusSlot,
    std::uint16_t clientStatusId,
    std::uint32_t shownTime,
    std::uint32_t timestamp = 0);

[[nodiscard]] ActorStatusUpdatePlan BuildActorStatusReplacementPlan(
    std::uint32_t actorId,
    std::uint16_t statusSlot,
    std::uint16_t clientStatusId,
    std::uint32_t shownTime,
    std::uint32_t timestamp = 0);

[[nodiscard]] std::optional<protocol::SubPacket> BuildActorStatusSnapshotPacket(
    std::uint32_t                          actorId,
    std::span<const CharacterStatusEffect> statusEffects,
    std::uint32_t                          timestamp = 0);

} // namespace bahamut::map
