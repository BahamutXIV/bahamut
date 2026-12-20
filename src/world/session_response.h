#pragma once

#include "client_session.h"
#include "protocol/base_packet.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::world
{

// PingActorId: the actor id carried by the keepalive ServerPing (SubPacketType
// 0x07). Server-selected value: retail 1.23b carries a per-ping server pointer
// here that the client does not validate, so a fixed constant is safe.
inline constexpr std::uint32_t kWorldSessionReadyActorId = 0x0E016EE5;

struct WorldResponseBuildResult
{
    std::vector<protocol::BasePacket> packets;
    std::vector<std::uint16_t>        subpacketTypes;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] std::optional<protocol::SubPacket> BuildWorldSessionReadyPacket(
    std::uint32_t targetSessionId,
    std::uint32_t timestamp);

[[nodiscard]] std::optional<protocol::SubPacket> BuildWorldHandshakePacket(
    std::uint32_t targetSessionId);

[[nodiscard]] std::optional<protocol::SubPacket> BuildWorldPingPacket(
    std::uint32_t targetSessionId,
    std::uint32_t timestamp);

[[nodiscard]] WorldResponseBuildResult BuildWorldResponsePackets(
    std::span<const WorldClientSendIntent> intents,
    std::uint32_t                          targetSessionId,
    std::uint32_t                          unixTimestamp,
    std::uint64_t                          baseTimestamp);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> SerializeWorldResponsePackets(
    std::span<const protocol::BasePacket> packets);

} // namespace bahamut::world
