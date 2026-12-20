#pragma once

#include "client_session.h"
#include "protocol/base_packet.h"
#include "route/route_table.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::world
{

enum class WorldPacketProcessorError
{
    None,
    InvalidBasePacket,
    UnsupportedCompressedPacket,
    UnsupportedPacket,
    InvalidPacket,
    UnsupportedConnectionType,
    MissingSession,
    MissingRoute,
    RepositoryFailure,
    SessionIdentityMismatch
};

struct WorldPacketProcessorResult
{
    WorldPacketProcessorError  error         = WorldPacketProcessorError::None;
    protocol::PacketParseError parseError    = protocol::PacketParseError::None;
    std::size_t                bytesRead     = 0;
    std::uint32_t              sessionId     = 0;
    bool                       handledPacket = false;
    // Populated by the session-ID frame so callers persist the peer's channel and owned session id.
    std::optional<WorldPeerChannel>    establishedIdentity;
    std::vector<WorldClientSendIntent> clientSends;
    std::vector<WorldClientPacketSend> clientPacketSends;
    std::vector<BackendSend>           backendSends;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] WorldPacketProcessorResult ProcessWorldClientBasePacket(
    std::span<const std::uint8_t>   bytes,
    WorldClientSessionRegistry&     registry,
    const RouteTable&               routeTable,
    std::uint32_t                   currentZoneId,
    std::optional<WorldPeerChannel> connectionIdentity,
    std::string_view                sourceAddress = {});

} // namespace bahamut::world
