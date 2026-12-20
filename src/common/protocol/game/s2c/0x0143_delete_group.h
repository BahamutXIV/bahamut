#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

[[nodiscard]] std::optional<SubPacket> BuildDeleteGroupPacket(
    std::uint32_t playerActorId,
    std::uint64_t groupId,
    std::uint32_t timestamp = 0);

// Retail deletes a monster party with its first three qwords zero and the
// group id in the fourth.
[[nodiscard]] std::optional<SubPacket> BuildDeleteMonsterGroupPacket(
    std::uint32_t playerActorId,
    std::uint64_t groupId,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
