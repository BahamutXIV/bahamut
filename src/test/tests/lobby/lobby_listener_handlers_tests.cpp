#include <catch2/catch_test_macros.hpp>

#include <array>
#include <asio.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "auth/account_session_lookup.h"
#include "common/db/keyed_fake_database.h"
#include "crypto/lobby_secure_crypto.h"
#include "harness/require.h"
#include "lobby/listener_handlers.h"
#include "net/tcp_listener.h"
#include "packets/c2s/0x0005_session.h"
#include "packets/secure_handshake_packet.h"
#include "protocol/base_packet.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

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

constexpr std::string_view kTicketPhrase = "Test Ticket Phrase";
constexpr std::uint32_t    kClientNumber = 0x12345678;

std::vector<std::uint8_t> MakeHandshakeFrame()
{
    std::vector<std::uint8_t> bytes(bahamut::protocol::lobby::kSecurityHandshakeBasePacketSize, 0);
    bytes[4] = 0x88;
    bytes[5] = 0x02;

    constexpr std::size_t kTicketOffset =
        bahamut::protocol::kBasePacketHeaderSize + bahamut::protocol::lobby::kSecurityHandshakeTicketPhraseOffset;
    for (std::size_t index = 0; index < kTicketPhrase.size(); ++index)
    {
        bytes[kTicketOffset + index] = static_cast<std::uint8_t>(kTicketPhrase[index]);
    }

    constexpr std::size_t kNumberOffset =
        bahamut::protocol::kBasePacketHeaderSize + bahamut::protocol::lobby::kSecurityHandshakeClientNumberOffset;
    for (std::size_t index = 0; index < 4; ++index)
    {
        bytes[kNumberOffset + index] = static_cast<std::uint8_t>((kClientNumber >> (index * 8)) & 0xFF);
    }
    return bytes;
}

// One subpacket per frame, with its body encrypted under the handshake key.
std::optional<std::vector<std::uint8_t>> MakeSecureFrame(const bahamut::protocol::SubPacket& subPacket)
{
    const std::vector<bahamut::protocol::SubPacket> subPackets{ subPacket };

    std::optional<bahamut::protocol::BasePacket> packet = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Zone,
        true,
        subPackets);
    bahamut::crypto::LobbySecureKeyResult key =
        bahamut::crypto::DeriveLobbySecureBlowfishKey(kTicketPhrase, kClientNumber);
    if (!packet.has_value() || !key.Succeeded())
    {
        return std::nullopt;
    }

    bahamut::crypto::LobbySecureBufferResult encrypted = bahamut::crypto::EncryptLobbySecureBlocks(
        key.key,
        std::span<const std::uint8_t>(packet->payload).subspan(bahamut::protocol::kSubPacketHeaderSize));
    if (!encrypted.Succeeded())
    {
        return std::nullopt;
    }

    packet->payload.resize(bahamut::protocol::kSubPacketHeaderSize);
    packet->payload.insert(packet->payload.end(), encrypted.bytes.begin(), encrypted.bytes.end());
    return bahamut::protocol::SerializeBasePacket(*packet);
}

// Drives the listener on this thread until one whole base packet has arrived.
bool PumpForBasePacket(bahamut::net::TcpListener& listener, asio::ip::tcp::socket& socket)
{
    std::vector<std::uint8_t> received;
    const auto                deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline)
    {
        listener.RunFor(std::chrono::milliseconds(5));

        asio::error_code error;
        if (socket.available(error) > 0 && !error)
        {
            std::array<std::uint8_t, 2048> buffer{};
            const std::size_t              read = socket.read_some(asio::buffer(buffer), error);
            received.insert(received.end(), buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(read));
        }

        std::optional<bahamut::protocol::BasePacketHeader> header =
            bahamut::protocol::ReadBasePacketHeader(received);
        if (header.has_value() && received.size() >= header->packetSize)
        {
            return true;
        }
    }
    return false;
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

TEST_CASE("The lobby connection outlasts the client's keepalives", "[lobby][lobby-listener-handlers]")
{
    bahamut::db::testing::ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::auth::kSelectAccountIdFromSessionSql),
        { "account_id" },
        { bahamut::db::testing::Row{ static_cast<std::int64_t>(42) } });

    bahamut::lobby::LobbySessionStore store;
    bahamut::net::TcpListenerConfig   config =
        bahamut::lobby::BuildLobbyListenerConfig("127.0.0.1", 0, store);
    BAHAMUT_REQUIRE(config.maxFollowUpReads == 0, "the lobby should not budget follow-up frames");

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "lobby listener should start");

    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);
    asio::error_code      error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address("127.0.0.1"), started.localEndpoint.port),
        error);
    BAHAMUT_REQUIRE(!error, "client should connect");

    const std::vector<std::uint8_t> handshake = MakeHandshakeFrame();
    asio::write(socket, asio::buffer(handshake), error);
    BAHAMUT_REQUIRE(!error, "handshake should send");
    BAHAMUT_REQUIRE(PumpForBasePacket(listener, socket), "handshake should be acknowledged");

    const std::array<std::uint8_t, 8>           keepaliveBody{};
    std::optional<bahamut::protocol::SubPacket> keepalive =
        bahamut::protocol::MakeDirectSubPacket(7, 0, keepaliveBody);
    BAHAMUT_REQUIRE(keepalive.has_value(), "keepalive subpacket should build");
    std::optional<std::vector<std::uint8_t>> keepaliveFrame = MakeSecureFrame(*keepalive);
    BAHAMUT_REQUIRE(keepaliveFrame.has_value(), "keepalive frame should build");
    for (int index = 0; index < 20; ++index)
    {
        asio::write(socket, asio::buffer(*keepaliveFrame), error);
        BAHAMUT_REQUIRE(!error, "keepalive should send");
        listener.RunFor(std::chrono::milliseconds(5));
    }

    std::optional<bahamut::protocol::SubPacket> request =
        bahamut::protocol::lobby::BuildSessionPacket(7, "active-session-token", "1.23b");
    BAHAMUT_REQUIRE(request.has_value(), "session subpacket should build");
    std::optional<std::vector<std::uint8_t>> requestFrame = MakeSecureFrame(*request);
    BAHAMUT_REQUIRE(requestFrame.has_value(), "session frame should build");
    asio::write(socket, asio::buffer(*requestFrame), error);
    BAHAMUT_REQUIRE(!error, "session request should send");
    BAHAMUT_REQUIRE(PumpForBasePacket(listener, socket), "a request after 20 keepalives should be answered");
    BAHAMUT_REQUIRE(store.sessions.size() == 1, "the connection should keep its lobby session");

    listener.RunFor(std::chrono::milliseconds(20));
    socket.non_blocking(true);
    std::array<std::uint8_t, 1> probe{};
    socket.read_some(asio::buffer(probe), error);
    BAHAMUT_REQUIRE(error == asio::error::would_block, "the socket should still be open");

    socket.close(error);
    listener.Stop();
    listener.Run();
}

} // namespace
