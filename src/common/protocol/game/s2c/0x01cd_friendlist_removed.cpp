#include "protocol/game/s2c/0x01cd_friendlist_removed.h"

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

std::optional<SubPacket> BuildFriendlistRemovedPacket(
    std::uint32_t    sourceActorId,
    bool             isSuccess,
    std::string_view nameToRemove,
    std::uint32_t    timestamp)
{
    ByteWriter payload(kFriendlistRemovedPayloadSize);
    if (!payload.WriteUInt8(isSuccess ? 1 : 0) || !WriteAsciiLimited(payload, nameToRemove, kSocialNameSize))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::FriendlistRemoved,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
