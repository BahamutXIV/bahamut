#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::protocol::map
{

enum class GroupWorkValueKind
{
    Byte,
    UInt16,
    UInt32,
    UInt64,
    Buffer
};

struct GroupWorkValue
{
    std::uint32_t             propertyId   = 0;
    GroupWorkValueKind        kind         = GroupWorkValueKind::Byte;
    std::uint64_t             integerValue = 0;
    std::vector<std::uint8_t> buffer;
};

[[nodiscard]] GroupWorkValue MakeGroupWorkByte(std::uint32_t propertyId, std::uint8_t value);
[[nodiscard]] GroupWorkValue MakeGroupWorkUInt16(std::uint32_t propertyId, std::uint16_t value);
[[nodiscard]] GroupWorkValue MakeGroupWorkUInt32(std::uint32_t propertyId, std::uint32_t value);
[[nodiscard]] GroupWorkValue MakeGroupWorkUInt64(std::uint32_t propertyId, std::uint64_t value);

[[nodiscard]] std::optional<SubPacket> BuildSynchGroupWorkValuesPacket(
    std::uint32_t                   playerActorId,
    std::uint64_t                   groupId,
    std::string_view                targetName,
    std::span<const GroupWorkValue> values,
    bool                            isMore    = false,
    std::uint32_t                   timestamp = 0);

// Splits values across packets that each fit the 135-byte stream; only the
// last packet carries the target marker.
[[nodiscard]] std::optional<std::vector<SubPacket>> BuildSynchGroupWorkValuesPackets(
    std::uint32_t                   playerActorId,
    std::uint64_t                   groupId,
    std::string_view                targetName,
    std::span<const GroupWorkValue> values,
    std::uint32_t                   timestamp = 0);

} // namespace bahamut::protocol::map
