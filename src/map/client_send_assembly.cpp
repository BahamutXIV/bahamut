#include "client_send_assembly.h"

#include "log/log.h"
#include "map_diagnostics.h"
#include "map_runtime_results.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <string>
#include <utility>

namespace bahamut::map
{

[[nodiscard]] std::optional<std::vector<std::uint8_t>> SerializeSubPackets(
    std::span<const bahamut::protocol::SubPacket> packets)
{
    std::vector<std::uint8_t> bytes;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        std::optional<std::vector<std::uint8_t>> serialized =
            bahamut::protocol::SerializeSubPacket(packet);
        if (!serialized.has_value())
        {
            return std::nullopt;
        }

        DebugEventsFmt(
            "trace-events action=PACKET opcode={} size={} sessionId={}",
            HexWord(packet.GameOpcode().value_or(packet.header.type)),
            serialized->size(),
            packet.header.targetId);

        bytes.insert(bytes.end(), serialized->begin(), serialized->end());
    }

    return bytes;
}

[[nodiscard]] std::vector<bahamut::protocol::SubPacket> OrderedClientSends(
    MapRuntimeResult& result)
{
    // See docs/server/seamless-streaming.md#crossing-bundle. KickEvent (0x012F)
    // follows spawn packets so the owner actor is event-ready.
    std::vector<bahamut::protocol::SubPacket> deferredKicks;
    {
        std::vector<bahamut::protocol::SubPacket> kept;
        kept.reserve(result.clientSends.size());
        for (bahamut::protocol::SubPacket& packet : result.clientSends)
        {
            std::optional<std::uint16_t> opcode = packet.GameOpcode();
            if (opcode.has_value() && *opcode == static_cast<std::uint16_t>(
                                                     bahamut::protocol::MapServerOpcode::KickEvent))
            {
                deferredKicks.push_back(std::move(packet));
            }
            else
            {
                kept.push_back(std::move(packet));
            }
        }
        result.clientSends = std::move(kept);
    }

    std::vector<bahamut::protocol::SubPacket> ordered;

    if (result.zoneInClientSends.empty())
    {
        ordered = std::move(result.clientSends);
    }
    else if (result.zoneInClientSendSegments.empty())
    {
        ordered = std::move(result.clientSends);
        ordered.insert(
            ordered.end(),
            std::make_move_iterator(result.zoneInClientSends.begin()),
            std::make_move_iterator(result.zoneInClientSends.end()));
    }
    else
    {
        ordered.reserve(result.clientSends.size() + result.zoneInClientSends.size());

        std::size_t clientIndex = 0;
        std::size_t zoneInIndex = 0;
        for (const ZoneInClientSendSegment& segment : result.zoneInClientSendSegments)
        {
            std::size_t insertIndex =
                std::min(segment.clientSendInsertIndex, result.clientSends.size());
            insertIndex = std::max(insertIndex, clientIndex);

            ordered.insert(
                ordered.end(),
                std::make_move_iterator(result.clientSends.begin() + clientIndex),
                std::make_move_iterator(result.clientSends.begin() + insertIndex));
            clientIndex = insertIndex;

            std::size_t segmentOffset =
                std::min(segment.zoneInClientSendOffset, result.zoneInClientSends.size());
            std::size_t segmentEnd =
                std::min(
                    segmentOffset + segment.zoneInClientSendCount,
                    result.zoneInClientSends.size());
            if (segmentEnd <= zoneInIndex)
            {
                continue;
            }

            segmentOffset = std::max(segmentOffset, zoneInIndex);
            ordered.insert(
                ordered.end(),
                std::make_move_iterator(result.zoneInClientSends.begin() + segmentOffset),
                std::make_move_iterator(result.zoneInClientSends.begin() + segmentEnd));
            zoneInIndex = segmentEnd;
        }

        ordered.insert(
            ordered.end(),
            std::make_move_iterator(result.clientSends.begin() + clientIndex),
            std::make_move_iterator(result.clientSends.end()));
        ordered.insert(
            ordered.end(),
            std::make_move_iterator(result.zoneInClientSends.begin() + zoneInIndex),
            std::make_move_iterator(result.zoneInClientSends.end()));
    }

    ordered.insert(
        ordered.end(),
        std::make_move_iterator(deferredKicks.begin()),
        std::make_move_iterator(deferredKicks.end()));
    return ordered;
}

// Stamp current Unix seconds on game-message packets whose timestamp is zero.
void StampGameMessageTimestamps(
    std::vector<bahamut::protocol::SubPacket>& packets)
{
    const auto now = std::chrono::system_clock::now();
    const auto seconds =
        std::chrono::duration_cast<std::chrono::seconds>(
            now.time_since_epoch())
            .count();
    const std::uint32_t stamp = static_cast<std::uint32_t>(seconds);
    for (bahamut::protocol::SubPacket& packet : packets)
    {
        if (!packet.gameMessage.has_value())
        {
            continue;
        }
        if (packet.gameMessage->timestamp != 0)
        {
            continue;
        }
        packet.gameMessage->timestamp = stamp;
    }
}

} // namespace bahamut::map
