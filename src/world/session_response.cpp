#include "session_response.h"

#include "protocol/opcodes.h"

#include <array>
#include <utility>

namespace bahamut::world
{
namespace
{

inline constexpr std::size_t kWorldTransportPingPayloadSize = 0x08;
inline constexpr std::size_t kWorldHandshakePayloadSize     = 0x28;

// World session handshake (SubPacketType 0x02). Bytes 0-3 are overwritten with
// the actor id below. Retail 1.23b capture evidence (15 samples) varies
// most trailing dwords per handshake - server-side heap pointers plus a
// timestamp that mirrors the sub-event counter - and the client does not
// validate them; only the dwords at offsets 16-23 (0xfe85fdc8 / 0x095b7ca8)
// are truly constant. The captured template below is safe to reuse as-is.
constexpr std::array<std::uint8_t, kWorldHandshakePayloadSize> kWorldHandshakeTemplate = {
    0x6C, 0x00, 0x00, 0x00, 0xC8, 0xD6, 0xAF, 0x2B, 0x38, 0x2B, 0x5F, 0x26, 0xB8, 0x8D, 0xF0, 0x2B, 0xC8, 0xFD, 0x85, 0xFE, 0xA8, 0x7C, 0x5B, 0x09, 0x38, 0x2B, 0x5F, 0x26, 0xC8, 0xD6, 0xAF, 0x2B, 0xB8, 0x8D, 0xF0, 0x2B, 0x88, 0xAF, 0x5E, 0x26
};

void WriteUInt32LittleEndian(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value)
{
    bytes[offset]     = static_cast<std::uint8_t>(value & 0xFF);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
    bytes[offset + 2] = static_cast<std::uint8_t>((value >> 16) & 0xFF);
    bytes[offset + 3] = static_cast<std::uint8_t>((value >> 24) & 0xFF);
}

[[nodiscard]] std::optional<protocol::SubPacket> BuildTimestampPacket(
    protocol::ClientSubPacketType type,
    std::uint32_t                 targetSessionId,
    std::uint32_t                 actorId,
    std::uint32_t                 timestamp)
{
    std::vector<std::uint8_t> payload(kWorldTransportPingPayloadSize, 0);
    WriteUInt32LittleEndian(payload, 0, actorId);
    WriteUInt32LittleEndian(payload, 4, timestamp);

    std::optional<protocol::SubPacket> packet = protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(type),
        0,
        payload);
    if (packet.has_value())
    {
        packet->header.targetId = targetSessionId;
    }

    return packet;
}

[[nodiscard]] std::optional<protocol::BasePacket> BuildSingleSubPacketBasePacket(
    const protocol::SubPacket& subPacket,
    std::uint64_t              baseTimestamp)
{
    return protocol::MakeBasePacket(
        protocol::ConnectionType::Unknown,
        true,
        std::span<const protocol::SubPacket>(&subPacket, 1),
        baseTimestamp);
}

[[nodiscard]] std::optional<protocol::SubPacket> BuildIntentPacket(
    WorldClientSendIntent intent,
    std::uint32_t         targetSessionId,
    std::uint32_t         unixTimestamp)
{
    switch (intent)
    {
        case WorldClientSendIntent::SessionReady:
            return BuildWorldSessionReadyPacket(targetSessionId, unixTimestamp);
        case WorldClientSendIntent::WorldHandshake:
            return BuildWorldHandshakePacket(targetSessionId);
    }

    return std::nullopt;
}

} // namespace

bool WorldResponseBuildResult::Succeeded() const
{
    return !packets.empty() && packets.size() == subpacketTypes.size();
}

std::optional<protocol::SubPacket> BuildWorldSessionReadyPacket(
    std::uint32_t targetSessionId,
    std::uint32_t timestamp)
{
    return BuildTimestampPacket(
        protocol::ClientSubPacketType::WorldSessionReady,
        targetSessionId,
        kWorldSessionReadyActorId,
        timestamp);
}

std::optional<protocol::SubPacket> BuildWorldHandshakePacket(std::uint32_t targetSessionId)
{
    std::vector<std::uint8_t> payload(
        kWorldHandshakeTemplate.begin(),
        kWorldHandshakeTemplate.end());
    WriteUInt32LittleEndian(payload, 0, targetSessionId);

    std::optional<protocol::SubPacket> packet = protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(protocol::ClientSubPacketType::WorldHandshake),
        0,
        payload);
    if (packet.has_value())
    {
        packet->header.targetId = targetSessionId;
    }

    return packet;
}

std::optional<protocol::SubPacket> BuildWorldPingPacket(
    std::uint32_t targetSessionId,
    std::uint32_t timestamp)
{
    return BuildTimestampPacket(
        protocol::ClientSubPacketType::WorldPing,
        targetSessionId,
        targetSessionId,
        timestamp);
}

WorldResponseBuildResult BuildWorldResponsePackets(
    std::span<const WorldClientSendIntent> intents,
    std::uint32_t                          targetSessionId,
    std::uint32_t                          unixTimestamp,
    std::uint64_t                          baseTimestamp)
{
    WorldResponseBuildResult result;
    result.packets.reserve(intents.size());
    result.subpacketTypes.reserve(intents.size());

    for (WorldClientSendIntent intent : intents)
    {
        std::optional<protocol::SubPacket> subPacket =
            BuildIntentPacket(intent, targetSessionId, unixTimestamp);
        if (!subPacket.has_value())
        {
            result.packets.clear();
            result.subpacketTypes.clear();
            return result;
        }

        std::optional<protocol::BasePacket> basePacket =
            BuildSingleSubPacketBasePacket(*subPacket, baseTimestamp);
        if (!basePacket.has_value())
        {
            result.packets.clear();
            result.subpacketTypes.clear();
            return result;
        }

        result.subpacketTypes.push_back(subPacket->header.type);
        result.packets.push_back(std::move(*basePacket));
    }

    return result;
}

std::optional<std::vector<std::uint8_t>> SerializeWorldResponsePackets(
    std::span<const protocol::BasePacket> packets)
{
    std::vector<std::uint8_t> bytes;
    for (const protocol::BasePacket& packet : packets)
    {
        std::optional<std::vector<std::uint8_t>> serialized =
            protocol::SerializeBasePacket(packet);
        if (!serialized.has_value())
        {
            return std::nullopt;
        }

        bytes.insert(bytes.end(), serialized->begin(), serialized->end());
    }

    return bytes;
}

} // namespace bahamut::world
