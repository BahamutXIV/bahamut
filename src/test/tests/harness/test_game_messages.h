#pragma once

#include "harness/test_player.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::test
{

struct GameMessageView
{
    std::uint16_t textId       = 0;
    std::size_t   paramsOffset = 0;
};

// The text id and Lua params offset of a game message send in any of the four
// families (opcodes 0x0157-0x016A). Other opcodes and short payloads read as empty.
[[nodiscard]] inline std::optional<GameMessageView> ReadGameMessage(
    std::uint16_t opcode, std::span<const std::uint8_t> payload)
{
    namespace map = bahamut::protocol::map;
    using bahamut::protocol::MapServerOpcode;
    const auto in = [opcode](MapServerOpcode first, MapServerOpcode last)
    {
        return opcode >= static_cast<std::uint16_t>(first) && opcode <= static_cast<std::uint16_t>(last);
    };
    GameMessageView view;
    std::size_t     textIdOffset = 0;
    if (in(MapServerOpcode::GameMessageWithActor1, MapServerOpcode::GameMessageWithActor5))
    {
        textIdOffset      = map::kGameMessageWithActorTextIdOffset;
        view.paramsOffset = map::kGameMessageWithActorLuaParamsOffset;
    }
    else if (in(MapServerOpcode::GameMessageCustomSender1, MapServerOpcode::GameMessageCustomSender5))
    {
        textIdOffset      = map::kGameMessageCustomSenderTextIdOffset;
        view.paramsOffset = map::kGameMessageCustomSenderSenderOffset + map::kGameMessageCustomSenderSize;
    }
    else if (in(MapServerOpcode::GameMessageDisplayIdSender1, MapServerOpcode::GameMessageDisplayIdSender5))
    {
        textIdOffset      = map::kGameMessageDisplayIdSenderTextIdOffset;
        view.paramsOffset = map::kGameMessageDisplayIdSenderLuaParamsOffset;
    }
    else if (in(MapServerOpcode::GameMessageWithoutActor1, MapServerOpcode::GameMessageWithoutActor5))
    {
        textIdOffset      = map::kGameMessageWithoutActorTextIdOffset;
        view.paramsOffset = map::kGameMessageWithoutActorLuaParamsOffset;
    }
    else
    {
        return std::nullopt;
    }
    if (payload.size() < textIdOffset + 2)
    {
        return std::nullopt;
    }
    view.textId = static_cast<std::uint16_t>(payload[textIdOffset] | (payload[textIdOffset + 1] << 8));
    return view;
}

[[nodiscard]] inline std::optional<GameMessageView> ReadGameMessage(const ClientSendView& send)
{
    return ReadGameMessage(send.opcode, send.payload);
}

[[nodiscard]] inline std::optional<GameMessageView> ReadGameMessage(const bahamut::protocol::SubPacket& packet)
{
    const std::optional<std::uint16_t> opcode = packet.GameOpcode();
    if (!opcode.has_value())
    {
        return std::nullopt;
    }
    return ReadGameMessage(*opcode, packet.payload);
}

// How many sends in the range carry the game message text id, in any family.
template <typename Sends>
[[nodiscard]] std::size_t CountGameMessages(const Sends& sends, std::uint16_t textId)
{
    std::size_t count = 0;
    for (const auto& send : sends)
    {
        const std::optional<GameMessageView> view = ReadGameMessage(send);
        if (view.has_value() && view->textId == textId)
        {
            ++count;
        }
    }
    return count;
}

template <typename Sends>
[[nodiscard]] bool HasGameMessage(const Sends& sends, std::uint16_t textId)
{
    return CountGameMessages(sends, textId) != 0;
}

} // namespace bahamut::test
