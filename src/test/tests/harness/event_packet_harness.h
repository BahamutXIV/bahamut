#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace bahamut::tests::harness
{

[[nodiscard]] std::optional<bahamut::protocol::SubPacket> BuildEventStartPacket(
    std::uint32_t                    sessionId,
    std::uint32_t                    triggerActorId,
    std::uint32_t                    ownerActorId,
    std::uint32_t                    serverCodes,
    std::uint32_t                    unknown,
    std::uint8_t                     eventType,
    std::string_view                 eventName,
    const std::vector<std::uint8_t>& luaParams,
    const std::vector<std::uint8_t>& nameFieldJunk = {});

[[nodiscard]] std::optional<bahamut::protocol::SubPacket> BuildEventUpdatePacket(
    std::uint32_t                    sessionId,
    std::uint32_t                    triggerActorId,
    std::uint32_t                    serverCodes,
    std::uint32_t                    unknown1,
    std::uint32_t                    unknown2,
    std::uint8_t                     eventType,
    const std::vector<std::uint8_t>& luaTail);

} // namespace bahamut::tests::harness
