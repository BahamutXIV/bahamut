#include "packets/s2c/0x0015_world_list.h"

#include "packets/support/wire_util.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace bahamut::protocol::lobby
{

std::optional<std::vector<SubPacket>> BuildWorldListPackets(
    std::uint64_t                   sequence,
    std::span<const WorldListEntry> worlds,
    std::uint32_t                   timestamp)
{
    std::vector<SubPacket> packets;
    std::size_t            totalCount = 0;

    do
    {
        std::size_t                 remainingCount = worlds.size() - totalCount;
        std::size_t                 chunkCount     = std::min<std::size_t>(remainingCount, kWorldListMaxPerPacket);
        std::optional<std::uint8_t> listTracker    = MakeListTracker(kWorldListMaxPerPacket, packets.size(), remainingCount);
        if (!listTracker.has_value())
        {
            return std::nullopt;
        }

        ByteWriter writer(kWorldListPayloadSize);
        if (!WriteListHeader(writer, sequence, *listTracker, static_cast<std::uint32_t>(chunkCount)))
        {
            return std::nullopt;
        }

        for (std::size_t index = 0; index < chunkCount; ++index)
        {
            const WorldListEntry& world = worlds[totalCount + index];
            if (world.id > std::numeric_limits<std::uint16_t>::max())
            {
                return std::nullopt;
            }

            if (!writer.WriteUInt16(static_cast<std::uint16_t>(world.id)) || !writer.WriteUInt16(world.listPosition) || !writer.WriteUInt32(world.population) || !writer.WriteUInt64(0) || !WritePaddedAscii(writer, world.name, kLobbyWorldNameSize))
            {
                return std::nullopt;
            }
        }

        if (!PadPayload(writer))
        {
            return std::nullopt;
        }

        std::optional<SubPacket> packet = MakeLobbyGameMessage(LobbyOpcode::WorldList, writer, timestamp);
        if (!packet.has_value())
        {
            return std::nullopt;
        }

        packets.push_back(std::move(*packet));
        totalCount += chunkCount;
    } while (totalCount < worlds.size());

    return packets;
}

} // namespace bahamut::protocol::lobby
