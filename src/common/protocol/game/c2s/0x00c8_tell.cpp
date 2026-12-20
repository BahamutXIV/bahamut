#include "protocol/game/c2s/0x00c8_tell.h"

#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace bahamut::protocol::world
{

bool TellMessagePacketParseResult::Succeeded() const
{
    return error == PacketParseError::None && packet.has_value();
}

TellMessagePacketParseResult ParseTellMessagePacket(const SubPacket& subPacket)
{
    std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
    if (!opcode.has_value() || *opcode != static_cast<std::uint16_t>(WorldClientOpcode::Tell))
    {
        return { std::nullopt, PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() <= kTellTargetNameSize)
    {
        return { std::nullopt, PacketParseError::Incomplete };
    }

    const std::span<const std::uint8_t> payload(subPacket.payload);
    const std::size_t                   messageSize =
        std::min(payload.size() - kTellTargetNameSize, kTellMessageTextSize);
    std::string targetName =
        game::support::ReadNulTerminatedText(payload.first(kTellTargetNameSize));
    std::string message =
        game::support::ReadNulTerminatedText(payload.subspan(kTellTargetNameSize, messageSize));
    if (targetName.empty())
    {
        return { std::nullopt, PacketParseError::InvalidPayload };
    }

    return { TellMessagePacket{ std::move(targetName), std::move(message) }, PacketParseError::None };
}

} // namespace bahamut::protocol::world
