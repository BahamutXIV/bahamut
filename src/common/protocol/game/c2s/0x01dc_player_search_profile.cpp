#include "protocol/game/c2s/0x01dc_player_search_profile.h"

#include "protocol/opcodes.h"

#include <algorithm>

namespace bahamut::protocol::map
{

std::optional<PlayerSearchProfile> ParsePlayerSearchProfilePacket(const SubPacket& packet)
{
    if (packet.GameOpcode() != static_cast<std::uint16_t>(MapClientOpcode::PlayerSearchProfile) ||
        packet.payload.size() != kPlayerSearchProfilePayloadSize)
    {
        return std::nullopt;
    }
    const auto& data = packet.payload;
    if (std::any_of(data.begin(), data.begin() + 4, [](auto byte)
                    {
                        return byte != 0;
                    }))
    {
        return std::nullopt;
    }
    const auto end = std::find(data.begin() + 0x14, data.begin() + 0x214, 0);
    if (end == data.begin() + 0x214)
    {
        return std::nullopt;
    }
    PlayerSearchProfile profile;
    profile.preferredClass = data[8];
    profile.regionMask     = data[0x0B];
    profile.status         = static_cast<std::uint16_t>(data[0x0E] | (data[0x0F] << 8));
    profile.comment.assign(data.begin() + 0x14, end);
    std::copy_n(data.begin() + 0x214, profile.classes.size(), profile.classes.begin());
    return profile;
}

} // namespace bahamut::protocol::map
