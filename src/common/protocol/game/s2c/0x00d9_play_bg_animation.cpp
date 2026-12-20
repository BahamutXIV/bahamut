#include "protocol/game/s2c/0x00d9_play_bg_animation.h"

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

inline constexpr std::size_t kSmallActorPayloadSize = 0x08;

} // namespace

std::optional<SubPacket> BuildPlayBGAnimationPacket(
    std::uint32_t    sourceActorId,
    std::string_view animationName,
    std::uint32_t    timestamp)
{
    ByteWriter payload(kSmallActorPayloadSize);
    if (!WriteAsciiLimited(payload, animationName, kSmallActorPayloadSize))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::PlayBGAnimation,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
