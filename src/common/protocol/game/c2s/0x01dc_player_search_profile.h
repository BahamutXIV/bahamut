#pragma once

#include "protocol/sub_packet.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kPlayerSearchProfilePayloadSize = 552;

// Profile selector 4 overrides normal online/party presentation in search rows.
inline constexpr std::uint16_t kPlayerSearchStatusAfk = 4;

struct PlayerSearchProfile
{
    std::uint8_t                 preferredClass = 0;
    std::uint8_t                 regionMask     = 0;
    std::uint16_t                status         = 0;
    std::string                  comment;
    std::array<std::uint8_t, 20> classes{};
};

// xivl-client-structs:manifests/search_recruitment_wire_contract.json#serverbound (0x01DC).
[[nodiscard]] std::optional<PlayerSearchProfile> ParsePlayerSearchProfilePacket(const SubPacket& packet);

} // namespace bahamut::protocol::map
