#include "protocol/game/s2c/0x013c_command_result_x00.h"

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

[[nodiscard]] bool WriteCommandResultHeader(
    std::vector<std::uint8_t>& payload,
    std::uint32_t              sourceActorId,
    std::uint32_t              animationId,
    std::uint32_t              count,
    std::uint16_t              commandId,
    std::uint16_t              footer)
{
    return WriteUInt32At(payload, kCommandResultSourceActorOffset, sourceActorId) && WriteUInt32At(payload, kCommandResultAnimationOffset, animationId) && WriteUInt32At(payload, kCommandResultCountOffset, count) && WriteUInt16At(payload, kCommandResultCommandIdOffset, commandId) && WriteUInt16At(payload, kCommandResultFooterOffset, footer);
}

} // namespace

std::optional<SubPacket> BuildCommandResultX00Packet(
    std::uint32_t sourceActorId,
    std::uint32_t animationId,
    std::uint16_t commandId,
    std::uint32_t timestamp)
{
    std::vector<std::uint8_t> payload(kCommandResultX00PayloadSize, 0);
    if (!WriteCommandResultHeader(
            payload,
            sourceActorId,
            animationId,
            0,
            commandId,
            kCommandResultX00Footer))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::CommandResultX00,
        sourceActorId,
        std::move(payload),
        timestamp);
}

} // namespace bahamut::protocol::map
