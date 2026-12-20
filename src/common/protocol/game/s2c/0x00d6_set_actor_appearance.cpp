#include "protocol/game/s2c/0x00d6_set_actor_appearance.h"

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

inline constexpr std::size_t kSetActorAppearancePayloadSize = 0x108;
inline constexpr std::size_t kSetActorAppearanceCountOffset = 0x100;

} // namespace

std::optional<SubPacket> BuildSetActorAppearancePacket(
    std::uint32_t                  sourceActorId,
    std::uint32_t                  modelId,
    std::span<const std::uint32_t> appearanceIds,
    std::uint32_t                  timestamp)
{
    if (appearanceIds.size() != kSetActorAppearanceIdCount)
    {
        return std::nullopt;
    }

    ByteWriter payload(kSetActorAppearancePayloadSize);
    if (!payload.WriteUInt32(modelId))
    {
        return std::nullopt;
    }

    for (std::size_t index = 0; index < appearanceIds.size(); ++index)
    {
        if (!payload.WriteUInt32(static_cast<std::uint32_t>(index)) || !payload.WriteUInt32(appearanceIds[index]))
        {
            return std::nullopt;
        }
    }

    if (!WriteZeroBytes(payload, kSetActorAppearanceCountOffset - payload.Size()) || !payload.WriteUInt32(static_cast<std::uint32_t>(appearanceIds.size())))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::SetActorAppearance,
        sourceActorId,
        PadPayload(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
