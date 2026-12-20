#pragma once

namespace bahamut::lobby
{

// Shared by the lobby packet handlers, the client session and the packet processor.
enum class LobbyError
{
    None,
    InvalidBasePacket,
    UnsupportedCompressedPacket,
    UnsupportedPacket,
    CryptoError,
    InvalidPacket,
    MissingAuthenticatedSession,
    QueryFailed,
    PacketBuildFailed
};

} // namespace bahamut::lobby
