#include "protocol/game/s2c/0x01cc_friendlist_added.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x01c9_add_blacklist.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteAsciiLimited;

std::optional<SubPacket> BuildFriendlistAddedPacket(
    std::uint32_t    sourceActorId,
    bool             isSuccess,
    std::uint64_t    friendId,
    bool             isOnline,
    std::string_view nameToAdd,
    std::uint32_t    timestamp)
{
    ByteWriter payload(kFriendlistAddedPayloadSize);
    if (!payload.WriteUInt64(friendId) || !payload.WriteUInt8(isOnline ? 1 : 0) || !payload.WriteUInt8(isSuccess ? 1 : 0) || !WriteAsciiLimited(payload, nameToAdd, kSocialNameSize))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::FriendlistAdded,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
