#include "protocol/game/s2c/0x01cf_friend_status.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;

std::optional<SubPacket> BuildFriendStatusPacket(
    std::uint32_t                      sourceActorId,
    std::span<const FriendStatusEntry> friendStatuses,
    std::uint32_t                      nextOffset,
    std::uint32_t                      timestamp)
{
    ByteWriter        payload(kFriendStatusPayloadSize);
    const std::size_t count = std::min(friendStatuses.size(), kFriendStatusMaxEntries);

    if (!payload.WriteUInt32(nextOffset) || !payload.WriteUInt32(static_cast<std::uint32_t>(count)))
    {
        return std::nullopt;
    }

    for (std::size_t index = 0; index < count; ++index)
    {
        if (!payload.WriteUInt64(friendStatuses[index].id) || !payload.WriteUInt64(friendStatuses[index].isOnline ? 1 : 0))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(
        MapServerOpcode::FriendStatus,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
