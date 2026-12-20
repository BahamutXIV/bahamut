#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>

#include "harness/require.h"
#include "lobby/listener_handlers.h"
#include "net/tcp_listener.h"

namespace
{

bahamut::net::TcpPeer MakePeer()
{
    return { "127.0.0.1", 54321 };
}

bahamut::net::TcpListenerEvent MakeEvent(bahamut::net::TcpListenerEventKind kind)
{
    bahamut::net::TcpListenerEvent event;
    event.kind = kind;
    event.peer = MakePeer();
    return event;
}

void RememberPeer(bahamut::lobby::LobbySessionStore& store)
{
    store.sessions[bahamut::net::FormatTcpPeer(MakePeer())] = bahamut::lobby::LobbyClientSession{};
}

TEST_CASE("A disconnect event forgets the lobby session", "[lobby][lobby-listener-handlers]")
{
    bahamut::lobby::LobbySessionStore store;
    RememberPeer(store);

    bahamut::lobby::ForgetLobbySessionOnTerminalEvent(
        store,
        MakeEvent(bahamut::net::TcpListenerEventKind::ClientDisconnected));

    BAHAMUT_REQUIRE(store.sessions.empty(), "a client disconnect should forget the peer's session");
}

TEST_CASE("An error event forgets the lobby session", "[lobby][lobby-listener-handlers]")
{
    bahamut::lobby::LobbySessionStore store;
    RememberPeer(store);

    bahamut::lobby::ForgetLobbySessionOnTerminalEvent(
        store,
        MakeEvent(bahamut::net::TcpListenerEventKind::Error));

    BAHAMUT_REQUIRE(store.sessions.empty(), "a terminal error should forget the peer's session");
}

TEST_CASE("A non-terminal event keeps the lobby session", "[lobby][lobby-listener-handlers]")
{
    bahamut::lobby::LobbySessionStore store;
    RememberPeer(store);

    bahamut::lobby::ForgetLobbySessionOnTerminalEvent(
        store,
        MakeEvent(bahamut::net::TcpListenerEventKind::FollowUpBytesReceived));

    BAHAMUT_REQUIRE(store.sessions.size() == 1, "traffic events should leave the peer's session in place");
}

} // namespace
