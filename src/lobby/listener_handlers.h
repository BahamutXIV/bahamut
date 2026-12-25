#pragma once

#include "lobby_client_session.h"
#include "net/tcp_listener.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace bahamut::lobby
{

// The client keeps the connection alive with its own records, so no frame
// count may end it. Zero is unlimited.
inline constexpr std::size_t kLobbyUnlimitedFollowUpReads = 0;

// Touched only from the listener thread, so it takes no lock.
struct LobbySessionStore
{
    std::unordered_map<std::string, LobbyClientSession> sessions;
};

// ClientDisconnected and Error both precede the listener closing the socket,
// so either drops the peer's session. Accept and stop errors carry the
// listener's own endpoint, which never keys the store, so they erase nothing.
void ForgetLobbySessionOnTerminalEvent(
    LobbySessionStore&                    store,
    const bahamut::net::TcpListenerEvent& event);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildLobbyFirstReadResponse(
    const bahamut::net::TcpPeer&  peer,
    std::span<const std::uint8_t> bytes,
    LobbySessionStore&            sessionStore);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildLobbyFollowUpResponse(
    const bahamut::net::TcpPeer&  peer,
    std::span<const std::uint8_t> bytes,
    LobbySessionStore&            sessionStore);

void LogLobbyListenerEvent(const bahamut::net::TcpListenerEvent& event);

// sessionStore must outlive the listener built from the config.
[[nodiscard]] bahamut::net::TcpListenerConfig BuildLobbyListenerConfig(
    std::string        address,
    std::uint16_t      port,
    LobbySessionStore& sessionStore);

} // namespace bahamut::lobby
