#include "protocol/game/s2c/0x0179_set_actor_status_all.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::CanWriteAt;
using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteAsciiLimited;
using support::WriteUInt16At;
using support::WriteUInt32At;
using support::WriteUInt8At;
using support::WriteZeroBytes;

namespace
{

inline constexpr std::size_t kSetActorStatusAllPayloadSize = 0x28;

} // namespace

std::optional<SubPacket> BuildSetActorStatusAllPacket(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint16_t> statusIds,
    std::uint32_t                  timestamp)
{
    ByteWriter        payload(kSetActorStatusAllPayloadSize);
    const std::size_t statusCount = std::min(statusIds.size(), kSetActorStatusAllCount);
    for (std::size_t index = 0; index < statusCount; ++index)
    {
        if (!payload.WriteUInt16(statusIds[index]))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetActorStatusAll,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
