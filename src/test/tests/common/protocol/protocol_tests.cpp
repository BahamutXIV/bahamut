#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "protocol/base_packet.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0006_login.h"
#include "protocol/game/c2s/0x0007_zone_in_complete.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

TEST_CASE("Byte reader and writer enforce bounds", "[common][protocol]")
{
    bahamut::protocol::ByteWriter writer(3);
    bool                          wrote = writer.WriteUInt16(0x1234) && writer.WriteUInt8(0x56);

    BAHAMUT_REQUIRE(wrote, "writer should fill exact capacity");

    BAHAMUT_REQUIRE(!writer.WriteUInt8(0x78), "writer should reject overflow");

    bahamut::protocol::ByteReader reader(writer.Bytes());
    std::optional<std::uint16_t>  first    = reader.ReadUInt16();
    std::optional<std::uint8_t>   second   = reader.ReadUInt8();
    std::optional<std::uint8_t>   overflow = reader.ReadUInt8();

    BAHAMUT_REQUIRE((first.has_value() && *first == 0x1234), "reader should read little-endian u16");
    BAHAMUT_REQUIRE((second.has_value() && *second == 0x56), "reader should read final byte");
    BAHAMUT_REQUIRE(!overflow.has_value(), "reader should reject overflow");
}

TEST_CASE("Game message sub-packet round-trips", "[common][protocol]")
{
    bahamut::protocol::ByteWriter payload(4);
    bool                          wrotePayload = payload.WriteUInt8(1) && payload.WriteUInt8(0) && payload.WriteUInt8(0) && payload.WriteUInt8(0);

    BAHAMUT_REQUIRE(wrotePayload, "session begin payload should fit");

    std::optional<bahamut::protocol::SubPacket> packet = bahamut::protocol::MakeGameMessageSubPacket(
        bahamut::protocol::kReservedBackendOpcodeFloor,
        0xAABBCCDD,
        payload.Bytes(),
        1234);

    BAHAMUT_REQUIRE(packet.has_value(), "game-message subpacket should build");

    std::optional<std::vector<std::uint8_t>> bytes = bahamut::protocol::SerializeSubPacket(*packet);
    BAHAMUT_REQUIRE(bytes.has_value(), "game-message subpacket should serialize");

    bahamut::protocol::SubPacketParseResult parsed = bahamut::protocol::ParseSubPacket(*bytes);
    BAHAMUT_REQUIRE(parsed.Succeeded(), "game-message subpacket should parse");

    const bahamut::protocol::SubPacket& parsedPacket = *parsed.packet;
    std::optional<std::uint16_t>        opcode       = parsedPacket.GameOpcode();

    BAHAMUT_REQUIRE(parsedPacket.header.subpacketSize == 0x24, "session begin wire size should be 0x24");
    BAHAMUT_REQUIRE(parsedPacket.header.type == bahamut::protocol::kGameMessageSubPacketType, "session begin should be game-message form");
    BAHAMUT_REQUIRE(parsedPacket.header.sourceId == 0xAABBCCDD, "session begin should carry session id in sourceId");
    BAHAMUT_REQUIRE((opcode.has_value() && *opcode == 0x1000), "session begin opcode should be 0x1000");
    BAHAMUT_REQUIRE(parsedPacket.payload.size() == 4, "session begin payload should be four bytes");
    BAHAMUT_REQUIRE(parsedPacket.payload[0] == 1, "session begin login flag should be first payload byte");
}

TEST_CASE("Base packet round-trips", "[common][protocol]")
{
    const std::uint8_t                          sessionFramePayload[] = { '0', '0', '0', '0', '0', '0', '0', '0', '4', '2', '0', '0' };
    std::optional<bahamut::protocol::SubPacket> sessionFrame          = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
        0x10,
        std::span<const std::uint8_t>(sessionFramePayload));

    bahamut::protocol::ByteWriter loginPayload(4);
    bool                          wrotePayload = loginPayload.WriteUInt32(0);

    std::optional<bahamut::protocol::SubPacket> login = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
        0x10,
        loginPayload.Bytes(),
        5678);

    BAHAMUT_REQUIRE((sessionFrame.has_value() && login.has_value() && wrotePayload), "base packet subpackets should build");

    std::vector<bahamut::protocol::SubPacket>    subPackets = { *sessionFrame, *login };
    std::optional<bahamut::protocol::BasePacket> packet     = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Zone,
        true,
        subPackets,
        0x1122334455667788);

    BAHAMUT_REQUIRE(packet.has_value(), "base packet should build");

    std::optional<std::vector<std::uint8_t>> bytes = bahamut::protocol::SerializeBasePacket(*packet);
    BAHAMUT_REQUIRE(bytes.has_value(), "base packet should serialize");

    bahamut::protocol::BasePacketParseResult parsed = bahamut::protocol::ParseBasePacket(*bytes);
    BAHAMUT_REQUIRE(parsed.Succeeded(), "base packet should parse");

    const bahamut::protocol::BasePacket& parsedPacket = *parsed.packet;
    BAHAMUT_REQUIRE(parsedPacket.header.isAuthenticated, "base packet should preserve auth flag");
    BAHAMUT_REQUIRE(parsedPacket.header.connectionType == bahamut::protocol::ConnectionType::Zone, "base packet should preserve connection type");
    BAHAMUT_REQUIRE(parsedPacket.header.numSubpackets == 2, "base packet should preserve subpacket count");
    BAHAMUT_REQUIRE(parsedPacket.subPackets.size() == 2, "base packet should parse both subpackets");

    std::optional<std::uint16_t> parsedOpcode = parsedPacket.subPackets[1].GameOpcode();
    BAHAMUT_REQUIRE(parsedPacket.subPackets[0].header.type == 0x0001, "first subpacket should be direct session-ID frame");
    BAHAMUT_REQUIRE((parsedOpcode.has_value() && *parsedOpcode == 0x0006), "second subpacket should be world login game opcode");
}

TEST_CASE("Base packet rejects a bad sub-packet count", "[common][protocol]")
{
    std::optional<bahamut::protocol::SubPacket> direct = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::WorldPing),
        0x20);

    BAHAMUT_REQUIRE(direct.has_value(), "direct subpacket should build");

    std::vector<bahamut::protocol::SubPacket>    subPackets = { *direct };
    std::optional<bahamut::protocol::BasePacket> packet     = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Chat,
        true,
        subPackets,
        1);

    std::optional<std::vector<std::uint8_t>> bytes = packet.has_value()
                                                         ? bahamut::protocol::SerializeBasePacket(*packet)
                                                         : std::nullopt;

    BAHAMUT_REQUIRE(bytes.has_value(), "base packet should serialize before corruption");

    (*bytes)[6]                                     = 2;
    bahamut::protocol::BasePacketParseResult parsed = bahamut::protocol::ParseBasePacket(*bytes);
    BAHAMUT_REQUIRE(!parsed.Succeeded(), "base packet should reject mismatched subpacket count");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::SubPacketCountMismatch, "base packet should report subpacket count mismatch");
}

TEST_CASE("Base packet rejects compressed data", "[common][protocol]")
{
    std::optional<bahamut::protocol::SubPacket> direct = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::WorldPing),
        0x20);

    std::vector<bahamut::protocol::SubPacket>    subPackets = direct.has_value()
                                                                  ? std::vector<bahamut::protocol::SubPacket>{ *direct }
                                                                  : std::vector<bahamut::protocol::SubPacket>{};
    std::optional<bahamut::protocol::BasePacket> packet     = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Zone,
        true,
        subPackets,
        1);

    std::optional<std::vector<std::uint8_t>> bytes = packet.has_value()
                                                         ? bahamut::protocol::SerializeBasePacket(*packet)
                                                         : std::nullopt;

    BAHAMUT_REQUIRE(bytes.has_value(), "base packet should serialize before setting compressed flag");

    (*bytes)[1]                                     = 1;
    bahamut::protocol::BasePacketParseResult parsed = bahamut::protocol::ParseBasePacket(*bytes);
    BAHAMUT_REQUIRE(!parsed.Succeeded(), "compressed base packet should not parse");
    BAHAMUT_REQUIRE(!parsed.packet.has_value(), "compressed base packet should not yield a packet");
    BAHAMUT_REQUIRE(parsed.error == bahamut::protocol::PacketParseError::UnsupportedCompression, "compressed base packet should report unsupported compression");
}

TEST_CASE("Backend sub-packet stream parses session begin and end packets", "[common][protocol]")
{
    bahamut::protocol::ByteWriter beginPayload(4);
    bool                          wroteBegin = beginPayload.WriteUInt8(0) && beginPayload.WriteUInt8(0) && beginPayload.WriteUInt8(0) && beginPayload.WriteUInt8(0);

    bahamut::protocol::ByteWriter endPayload(0x18);
    bool                          wroteEnd = endPayload.WriteUInt32(193) && endPayload.WriteUInt16(1) && endPayload.WriteFloat32(1.0F) && endPayload.WriteFloat32(2.0F) && endPayload.WriteFloat32(3.0F) && endPayload.WriteFloat32(4.0F) && endPayload.WriteUInt16(0);

    std::optional<bahamut::protocol::SubPacket> begin = bahamut::protocol::MakeGameMessageSubPacket(
        bahamut::protocol::kReservedBackendOpcodeFloor,
        0x100,
        beginPayload.Bytes());

    std::optional<bahamut::protocol::SubPacket> end = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::kReservedBackendOpcodeFloor + 1),
        0x100,
        endPayload.Bytes());

    BAHAMUT_REQUIRE((wroteBegin && wroteEnd && begin.has_value() && end.has_value()), "backend packets should build");

    std::optional<std::vector<std::uint8_t>> beginBytes = bahamut::protocol::SerializeSubPacket(*begin);
    std::optional<std::vector<std::uint8_t>> endBytes   = bahamut::protocol::SerializeSubPacket(*end);

    BAHAMUT_REQUIRE((beginBytes.has_value() && endBytes.has_value()), "backend packets should serialize");

    std::vector<std::uint8_t> stream;
    stream.insert(stream.end(), beginBytes->begin(), beginBytes->end());
    stream.insert(stream.end(), endBytes->begin(), endBytes->end());

    bahamut::protocol::SubPacketStreamParseResult parsed = bahamut::protocol::ParseSubPacketStream(stream);
    BAHAMUT_REQUIRE(parsed.Succeeded(), "backend raw subpacket stream should parse");

    std::optional<std::uint16_t> firstOpcode  = parsed.packets[0].GameOpcode();
    std::optional<std::uint16_t> secondOpcode = parsed.packets[1].GameOpcode();

    BAHAMUT_REQUIRE(parsed.packets.size() == 2, "backend stream should contain two subpackets");
    BAHAMUT_REQUIRE((firstOpcode.has_value() && *firstOpcode == 0x1000), "first backend opcode should be session begin");
    BAHAMUT_REQUIRE((secondOpcode.has_value() && *secondOpcode == 0x1001), "second backend opcode should be session end");
    BAHAMUT_REQUIRE(parsed.packets[1].header.subpacketSize == 0x38, "session end wire size should be 0x38");
}

TEST_CASE("Language code packet parses the login payload", "[common][protocol]")
{
    bahamut::protocol::ByteWriter payload(8);
    bool                          wrotePayload = payload.WriteUInt32(0x11223344) && payload.WriteUInt32(1);

    std::optional<bahamut::protocol::SubPacket> packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
        0x100,
        payload.Bytes());

    BAHAMUT_REQUIRE((wrotePayload && packet.has_value()), "language code packet should build");

    bahamut::protocol::map::LanguageCodePacketParseResult parsed =
        bahamut::protocol::map::ParseLanguageCodePacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "language code packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->unknown == 0x11223344, "language code packet should preserve unknown field");
    BAHAMUT_REQUIRE(parsed.packet->languageCode == 1, "language code packet should preserve language code");
}

TEST_CASE("Measuring a base packet frame needs more bytes on a short header", "[common][protocol]")
{
    std::vector<std::uint8_t>                       shortHeader(bahamut::protocol::kBasePacketHeaderSize - 1, 0);
    bahamut::protocol::BasePacketFrameMeasureResult measured =
        bahamut::protocol::MeasureBasePacketFrame(shortHeader);

    BAHAMUT_REQUIRE(measured.kind == bahamut::protocol::BasePacketFrameMeasure::NeedMoreBytes, "a header-short buffer should need more bytes");
}

TEST_CASE("Measuring a base packet frame reports the frame size", "[common][protocol]")
{
    std::optional<bahamut::protocol::SubPacket> direct = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::WorldPing),
        0x20);
    BAHAMUT_REQUIRE(direct.has_value(), "direct subpacket should build for frame measurement");

    std::vector<bahamut::protocol::SubPacket>    subPackets = { *direct };
    std::optional<bahamut::protocol::BasePacket> packet     = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Chat,
        true,
        subPackets,
        1);
    std::optional<std::vector<std::uint8_t>> bytes = packet.has_value()
                                                         ? bahamut::protocol::SerializeBasePacket(*packet)
                                                         : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "base packet should serialize for frame measurement");

    bahamut::protocol::BasePacketFrameMeasureResult measured =
        bahamut::protocol::MeasureBasePacketFrame(*bytes);

    BAHAMUT_REQUIRE(measured.kind == bahamut::protocol::BasePacketFrameMeasure::Frame, "a complete header should measure as a frame");
    BAHAMUT_REQUIRE(measured.frameSize == bytes->size(), "measured frame size should equal the serialized packet size");
}

TEST_CASE("Measuring a base packet frame rejects a packet size below the header", "[common][protocol]")
{
    std::vector<std::uint8_t> bytes(bahamut::protocol::kBasePacketHeaderSize, 0);
    bytes[4] = static_cast<std::uint8_t>(bahamut::protocol::kBasePacketHeaderSize - 1);
    bytes[5] = 0;

    bahamut::protocol::BasePacketFrameMeasureResult measured =
        bahamut::protocol::MeasureBasePacketFrame(bytes);

    BAHAMUT_REQUIRE(measured.kind == bahamut::protocol::BasePacketFrameMeasure::Invalid, "a packetSize below the header size should be invalid");
}

TEST_CASE("Zone-in-complete packet parses its payload", "[common][protocol]")
{
    bahamut::protocol::ByteWriter payload(8);
    bool                          wrotePayload = payload.WriteUInt32(0x11223344) && payload.WriteUInt32(0xFFFFFFFE);

    std::optional<bahamut::protocol::SubPacket> packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ZoneInComplete),
        0x100,
        payload.Bytes());

    BAHAMUT_REQUIRE((wrotePayload && packet.has_value()), "zone-in complete packet should build");

    bahamut::protocol::map::ZoneInCompletePacketParseResult parsed =
        bahamut::protocol::map::ParseZoneInCompletePacket(*packet);

    BAHAMUT_REQUIRE(parsed.Succeeded(), "zone-in complete packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->timestamp == 0x11223344, "zone-in complete packet should preserve timestamp");
    BAHAMUT_REQUIRE(parsed.packet->arrivalValue == -2, "zone-in complete packet should preserve signed unknown field");
}

} // namespace
