#include "protocol/game/s2c/0x01cb_send_blacklist.h"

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

std::optional<SubPacket> BuildSendBlacklistPacket(
    std::uint32_t                sourceActorId,
    std::span<const std::string> blacklistedNames,
    std::size_t                  offset,
    std::uint32_t                timestamp)
{
    ByteWriter        payload(kSendBlacklistPayloadSize);
    const std::size_t available = offset < blacklistedNames.size()
                                      ? blacklistedNames.size() - offset
                                      : 0;
    const std::size_t count     = std::min(available, kSendBlacklistMaxNames);

    // A nonzero first word is the offset the client asks for next, and zero ends the list.
    const std::size_t sent = offset + count;
    const std::size_t next = sent < blacklistedNames.size() ? sent : 0;

    if (!payload.WriteUInt32(static_cast<std::uint32_t>(next)) || !payload.WriteUInt32(static_cast<std::uint32_t>(count)))
    {
        return std::nullopt;
    }

    for (std::size_t index = 0; index < count; ++index)
    {
        if (!WriteAsciiLimited(payload, blacklistedNames[offset + index], kSocialNameSize) || !WriteZeroBytes(payload, kSocialNameSize - std::min(blacklistedNames[offset + index].size(), kSocialNameSize)))
        {
            return std::nullopt;
        }
    }

    return MakeMapServerPacket(
        MapServerOpcode::SendBlacklist,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
