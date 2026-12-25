#include "protocol/game/s2c/0x01ce_send_friendlist.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x01c9_add_blacklist.h"
#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::PadPayload;
using support::WriteAsciiLimited;
using support::WriteZeroBytes;

std::optional<SubPacket> BuildSendFriendlistPacket(
    std::uint32_t                    sourceActorId,
    std::span<const FriendlistEntry> friends,
    std::size_t                      offset,
    std::uint32_t                    timestamp)
{
    ByteWriter        payload(kSendFriendlistPayloadSize);
    const std::size_t available = offset < friends.size()
                                      ? friends.size() - offset
                                      : 0;
    const std::size_t count     = std::min(available, kSendFriendlistMaxNames);

    // A nonzero first word is the offset the client asks for next, and zero ends the list.
    const std::size_t sent = offset + count;
    const std::size_t next = sent < friends.size() ? sent : 0;

    if (!payload.WriteUInt32(static_cast<std::uint32_t>(next)) || !payload.WriteUInt32(static_cast<std::uint32_t>(count)))
    {
        return std::nullopt;
    }

    for (std::size_t index = 0; index < count; ++index)
    {
        const FriendlistEntry& entry = friends[offset + index];
        // The client reads the 0x20 name field as a C string, so it must be NUL padded before the id.
        const std::size_t nameBytes = std::min(entry.name.size(), kSocialNameSize);
        if (!WriteAsciiLimited(payload, entry.name, kSocialNameSize) || !WriteZeroBytes(payload, kSocialNameSize - nameBytes) || !payload.WriteUInt64(entry.id))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(
        MapServerOpcode::SendFriendlist,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
