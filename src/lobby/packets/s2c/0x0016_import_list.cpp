#include "packets/s2c/0x0016_import_list.h"

#include "packets/support/wire_util.h"

#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace bahamut::protocol::lobby
{
namespace
{

std::string MakeImportName(std::string_view name)
{
    if (name.find(' ') == std::string_view::npos)
    {
        std::string withLastName(name);
        withLastName += " Last";
        return withLastName;
    }

    return std::string(name);
}

} // namespace

std::optional<std::vector<SubPacket>> BuildImportListPackets(
    std::uint64_t                sequence,
    std::span<const std::string> names,
    std::uint32_t                timestamp)
{
    std::vector<SubPacket> packets;
    std::size_t            totalCount = 0;

    do
    {
        std::size_t                 remainingCount = names.size() - totalCount;
        std::size_t                 chunkCount     = std::min<std::size_t>(remainingCount, kImportListMaxPerPacket);
        std::optional<std::uint8_t> listTracker    = MakeListTracker(kImportListMaxPerPacket, packets.size(), remainingCount);
        if (!listTracker.has_value())
        {
            return std::nullopt;
        }

        ByteWriter writer(kImportListPayloadSize);
        if (!WriteListHeader(writer, sequence, *listTracker, static_cast<std::uint32_t>(chunkCount)))
        {
            return std::nullopt;
        }

        for (std::size_t index = 0; index < chunkCount; ++index)
        {
            std::string importName = MakeImportName(names[totalCount + index]);
            if (!writer.WriteUInt32(0) || !writer.WriteUInt32(static_cast<std::uint32_t>(totalCount + index)) || !WritePaddedAscii(writer, importName, kLobbyImportNameSize))
            {
                return std::nullopt;
            }
        }

        if (!PadPayload(writer))
        {
            return std::nullopt;
        }

        std::optional<SubPacket> packet = MakeLobbyGameMessage(LobbyOpcode::ImportList, writer, timestamp);
        if (!packet.has_value())
        {
            return std::nullopt;
        }

        packets.push_back(std::move(*packet));
        totalCount += chunkCount;
    } while (totalCount < names.size());

    return packets;
}

} // namespace bahamut::protocol::lobby
