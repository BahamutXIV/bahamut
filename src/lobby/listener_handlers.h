#pragma once

#include "lobby_client_session.h"
#include "net/tcp_listener.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace bahamut::lobby
{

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

} // namespace bahamut::lobby
