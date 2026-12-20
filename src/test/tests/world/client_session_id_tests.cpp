#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string_view>
#include <vector>

#include "client_session_admission.h"
#include "harness/require.h"
#include "harness/session_id_frame.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

TEST_CASE("Session ID frame parses a decimal session id", "[world][client-session-id]")
{
    std::vector<std::uint8_t> payload(0x20, 0);
    const std::uint8_t        session[] = { '0', '0', '0', '0', '0', '0', '0', '0', '0', '4', '2', '7' };
    for (std::size_t index = 0; index < std::size(session); ++index)
    {
        payload[0x04 + index] = session[index];
    }

    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
        0,
        payload);

    BAHAMUT_REQUIRE(subPacket.has_value(), "session-ID frame should build");

    bahamut::world::ClientSessionIdParseResult parsed = bahamut::world::ParseClientSessionId(*subPacket);
    BAHAMUT_REQUIRE(parsed.Succeeded(), "session-ID frame should parse");
    BAHAMUT_REQUIRE(*parsed.sessionId == 427, "session-ID frame should parse decimal session id at subpacket payload offset 0x04");
}

TEST_CASE("Session ID frame parses a null-padded session id", "[world][client-session-id]")
{
    std::vector<std::uint8_t> payload(0x20, 0);
    const std::uint8_t        session[] = { '1', '0', '0' };
    for (std::size_t index = 0; index < std::size(session); ++index)
    {
        payload[0x04 + index] = session[index];
    }

    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
        0,
        payload);

    BAHAMUT_REQUIRE(subPacket.has_value(), "null-padded session-ID frame should build");

    bahamut::world::ClientSessionIdParseResult parsed =
        bahamut::world::ParseClientSessionId(*subPacket);
    BAHAMUT_REQUIRE(parsed.Succeeded(), "null-padded session-ID frame should parse");
    BAHAMUT_REQUIRE(*parsed.sessionId == 100, "session-ID frame should parse decimal prefix before NUL padding");
}

TEST_CASE("Session ID frame rejects a non-decimal payload", "[world][client-session-id]")
{
    std::vector<std::uint8_t> payload(0x20, static_cast<std::uint8_t>('0'));
    payload[0x04] = static_cast<std::uint8_t>('x');

    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
        0,
        payload);

    BAHAMUT_REQUIRE(subPacket.has_value(), "invalid session-ID frame should build");

    bahamut::world::ClientSessionIdParseResult parsed = bahamut::world::ParseClientSessionId(*subPacket);
    BAHAMUT_REQUIRE(!parsed.Succeeded(), "session-ID frame parser should reject non-decimal session id");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::InvalidPayload, "session-ID frame parser should report invalid payload");
}

TEST_CASE("Built session ID frame round-trips through the server parser", "[world][client-session-id]")
{
    std::optional<bahamut::protocol::SubPacket> built =
        bahamut::tests::harness::BuildSessionIdFrame(0x100);
    BAHAMUT_REQUIRE(built.has_value(), "session-ID frame build should succeed");

    bahamut::world::ClientSessionIdParseResult parsed =
        bahamut::world::ParseClientSessionId(*built);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "built session-ID frame should parse");
    BAHAMUT_REQUIRE(*parsed.sessionId == 0x100, "built session-ID frame should round-trip the session id");
}

TEST_CASE("Built session ID frame round-trips the largest session id", "[world][client-session-id]")
{
    std::optional<bahamut::protocol::SubPacket> built =
        bahamut::tests::harness::BuildSessionIdFrame(4294967295U);
    BAHAMUT_REQUIRE(built.has_value(), "session-ID frame build should succeed for the largest uint32 session id");

    bahamut::world::ClientSessionIdParseResult parsed =
        bahamut::world::ParseClientSessionId(*built);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "session-ID frame built from the largest uint32 session id should parse");
    BAHAMUT_REQUIRE(*parsed.sessionId == 4294967295U, "session-ID frame built from the largest uint32 session id should round-trip it");
}

} // namespace
