#include "protocol/game/s2c/0x018d_party_map_marker_update.h"

#include "protocol/game/support/make_packet.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <vector>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

using support::MakeMapServerPacket;
using support::WriteFloat32At;
using support::WriteUInt32At;
using support::WriteUInt64At;

namespace
{

inline constexpr std::size_t kPartyMapMarkerUpdatePayloadSize   = 0x298;
inline constexpr std::size_t kPartyMapMarkerUpdateMarkersOffset = 0x10;
inline constexpr std::size_t kPartyMapMarkerUpdateMarkerStride  = 0x28;
inline constexpr std::size_t kPartyMapMarkerUpdateCountOffset   = 0x290;

} // namespace

std::optional<SubPacket> BuildPartyMapMarkerUpdatePacket(
    std::uint32_t                   playerActorId,
    std::uint64_t                   groupId,
    std::uint32_t                   groupType,
    std::span<const PartyMapMarker> markers,
    std::uint32_t                   timestamp)
{
    std::vector<std::uint8_t> payload(kPartyMapMarkerUpdatePayloadSize, 0);
    if (!WriteUInt64At(payload, 0x00, groupId) || !WriteUInt32At(payload, 0x08, groupType))
    {
        return std::nullopt;
    }

    const std::size_t count = std::min(markers.size(), kPartyMapMarkerMaxCount);
    for (std::size_t index = 0; index < count; ++index)
    {
        const std::size_t offset =
            kPartyMapMarkerUpdateMarkersOffset + (index * kPartyMapMarkerUpdateMarkerStride);
        const PartyMapMarker& marker = markers[index];
        if (!WriteUInt32At(payload, offset, marker.playerId) || !WriteUInt32At(payload, offset + 0x08, marker.unknown) || !WriteFloat32At(payload, offset + 0x14, marker.x) || !WriteFloat32At(payload, offset + 0x18, marker.y) || !WriteFloat32At(payload, offset + 0x1C, marker.z) || !WriteFloat32At(payload, offset + 0x20, marker.orientation))
        {
            return std::nullopt;
        }
    }

    if (!WriteUInt32At(
            payload,
            kPartyMapMarkerUpdateCountOffset,
            static_cast<std::uint32_t>(count)))
    {
        return std::nullopt;
    }

    return MakeMapServerPacket(
        MapServerOpcode::PartyMapMarkerUpdate,
        playerActorId,
        payload,
        timestamp);
}

} // namespace bahamut::protocol::map
