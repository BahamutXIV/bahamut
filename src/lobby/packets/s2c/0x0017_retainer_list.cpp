#include "packets/s2c/0x0017_retainer_list.h"

#include "packets/support/wire_util.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace bahamut::protocol::lobby
{

std::optional<std::vector<SubPacket>> BuildRetainerListPackets(
    std::uint64_t                      sequence,
    std::span<const RetainerListEntry> retainers,
    std::uint32_t                      timestamp)
{
    std::vector<SubPacket> packets;
    std::size_t            totalCount = 0;
    // The client keys a retainer by its owner and a nonzero per-owner number.
    std::unordered_map<std::uint32_t, std::uint16_t> ownerCounts;

    do
    {
        std::size_t                 remainingCount = retainers.size() - totalCount;
        std::size_t                 chunkCount     = std::min<std::size_t>(remainingCount, kRetainerListMaxPerPacket);
        std::optional<std::uint8_t> listTracker    = MakeListTracker(kRetainerListMaxPerPacket, packets.size(), remainingCount);
        if (!listTracker.has_value())
        {
            return std::nullopt;
        }

        ByteWriter writer(kRetainerListPayloadSize);
        if (!WriteListHeader(writer, sequence, *listTracker, static_cast<std::uint32_t>(chunkCount)))
        {
            return std::nullopt;
        }

        if (chunkCount > 0 && (!writer.WriteUInt64(0) || !writer.WriteUInt32(0)))
        {
            return std::nullopt;
        }

        for (std::size_t index = 0; index < chunkCount; ++index)
        {
            const RetainerListEntry& retainer    = retainers[totalCount + index];
            const std::uint16_t      ownerNumber = ++ownerCounts[retainer.characterId];
            if (!writer.WriteUInt32(retainer.id) || !writer.WriteUInt32(retainer.characterId) || !writer.WriteUInt16(ownerNumber) || !writer.WriteUInt16(retainer.renameRequired ? kRetainerRenameRequiredBit : 0) || !writer.WriteUInt32(0) || !WritePaddedAscii(writer, retainer.name, kLobbyRetainerNameSize))
            {
                return std::nullopt;
            }
        }

        if (!PadPayload(writer))
        {
            return std::nullopt;
        }

        std::optional<SubPacket> packet = MakeLobbyGameMessage(LobbyOpcode::RetainerList, writer, timestamp);
        if (!packet.has_value())
        {
            return std::nullopt;
        }

        packets.push_back(std::move(*packet));
        totalCount += chunkCount;
    } while (totalCount < retainers.size());

    return packets;
}

} // namespace bahamut::protocol::lobby
