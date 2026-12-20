#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x0005_set_map.h"
#include "protocol/game/s2c/0x0006_mass_delete_actor_start.h"
#include "protocol/game/s2c/0x0007_delete_all_actors.h"
#include "protocol/game/s2c/0x000c_set_music.h"
#include "protocol/game/s2c/0x000d_set_weather.h"
#include "protocol/game/s2c/0x0010_set_dalamud.h"
#include "protocol/game/s2c/0x00e2_unknown_0xe2.h"
#include "protocol/game/s2c/0x0146_inventory_set_begin.h"
#include "protocol/game/s2c/0x0147_inventory_set_end.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"
#include "protocol/game/s2c/0x017b_change_shadow_actor_flag.h"
#include "protocol/game/s2c/mass_delete_actor.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

std::optional<bahamut::protocol::SubPacket> RoundTrip(const bahamut::protocol::SubPacket& packet)
{
    std::optional<std::vector<std::uint8_t>> bytes = bahamut::protocol::SerializeSubPacket(packet);
    if (!bytes.has_value())
    {
        return std::nullopt;
    }

    bahamut::protocol::SubPacketParseResult parsed = bahamut::protocol::ParseSubPacket(*bytes);
    if (!parsed.Succeeded())
    {
        return std::nullopt;
    }

    return std::move(parsed.packet);
}

std::uint32_t ReadUInt32At(const bahamut::protocol::SubPacket& packet, std::size_t offset)
{
    if (offset + sizeof(std::uint32_t) > packet.payload.size())
    {
        return 0;
    }

    const std::uint8_t* ptr = packet.payload.data() + offset;
    return static_cast<std::uint32_t>(ptr[0]) | (static_cast<std::uint32_t>(ptr[1]) << 8) | (static_cast<std::uint32_t>(ptr[2]) << 16) | (static_cast<std::uint32_t>(ptr[3]) << 24);
}

bool PayloadTailIsZero(const bahamut::protocol::SubPacket& packet, std::size_t start)
{
    for (std::size_t index = start; index < packet.payload.size(); ++index)
    {
        if (packet.payload[index] != 0)
        {
            return false;
        }
    }

    return true;
}

TEST_CASE("Delete all actors packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildDeleteAllActorsPacket(0x100, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "DeleteAllActorsPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "DeleteAllActorsPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "DeleteAllActorsPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "DeleteAllActorsPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::DeleteAllActors), "DeleteAllActorsPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "DeleteAllActorsPacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "DeleteAllActorsPacket should use eight-byte payload");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 0), "DeleteAllActorsPacket payload should be zeroed");
}

TEST_CASE("Mass delete actor start packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildMassDeleteActorStartPacket(0x100, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "MassDeleteActorStartPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "MassDeleteActorStartPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "MassDeleteActorStartPacket should use packet size");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::MassDeleteActorStart), "MassDeleteActorStartPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kMassDeleteActorStartPayloadSize, "MassDeleteActorStartPacket should use 8-byte payload");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 0), "MassDeleteActorStartPacket payload should be zeroed");
}

TEST_CASE("Mass delete actor X11 packet round-trips", "[common][zone-in-packet]")
{
    const std::array<std::uint32_t, 3>          exempt = { 0x10A, 0x10B, 0x10C };
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildMassDeleteActorX11Packet(0x100, exempt);
    BAHAMUT_REQUIRE(packet.has_value(), "MassDeleteActorX11Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "MassDeleteActorX11Packet should round trip");

    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::MassDeleteActorX11), "MassDeleteActorX11Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kMassDeleteActorX11PayloadSize, "MassDeleteActorX11Packet should use 48-byte payload");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, bahamut::protocol::map::kMassDeleteActorX11CountOffset) == 3, "MassDeleteActorX11Packet should write count prefix");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, bahamut::protocol::map::kMassDeleteActorX11ActorsOffset) == 0x10A, "MassDeleteActorX11Packet should write first exempt actor");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, bahamut::protocol::map::kMassDeleteActorX11ActorsOffset + 4) == 0x10B, "MassDeleteActorX11Packet should write second exempt actor");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, bahamut::protocol::map::kMassDeleteActorX11ActorsOffset + 8) == 0x10C, "MassDeleteActorX11Packet should write third exempt actor");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, bahamut::protocol::map::kMassDeleteActorX11ActorsOffset + 12), "MassDeleteActorX11Packet should zero remaining actor slots");
}

TEST_CASE("Mass delete actor X16 packet round-trips", "[common][zone-in-packet]")
{
    const std::array<std::uint32_t, 2>          exempt = { 0x200, 0x201 };
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildMassDeleteActorX16Packet(0x100, exempt);
    BAHAMUT_REQUIRE(packet.has_value(), "MassDeleteActorX16Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "MassDeleteActorX16Packet should round trip");

    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::MassDeleteActorX16), "MassDeleteActorX16Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kMassDeleteActorX16PayloadSize, "MassDeleteActorX16Packet should use 80-byte payload");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, 0) == 0x200, "MassDeleteActorX16Packet should write first exempt actor at offset 0");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, 4) == 0x201, "MassDeleteActorX16Packet should write second exempt actor at offset 4");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 8), "MassDeleteActorX16Packet should zero remaining slots");
}

TEST_CASE("Mass delete actor X32 packet round-trips", "[common][zone-in-packet]")
{
    const std::array<std::uint32_t, 1>          exempt = { 0xABCD };
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildMassDeleteActorX32Packet(0x100, exempt);
    BAHAMUT_REQUIRE(packet.has_value(), "MassDeleteActorX32Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);

    BAHAMUT_REQUIRE(roundTrip.has_value(), "MassDeleteActorX32Packet should round trip");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::MassDeleteActorX32), "MassDeleteActorX32Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kMassDeleteActorX32PayloadSize, "MassDeleteActorX32Packet should use 160-byte payload");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, 0) == 0xABCD, "MassDeleteActorX32Packet should write exempt actor at offset 0");
}

TEST_CASE("Mass delete actor X64 packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildMassDeleteActorX64Packet(0x100, {});
    BAHAMUT_REQUIRE(packet.has_value(), "MassDeleteActorX64Packet should build with empty exempt list");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);

    BAHAMUT_REQUIRE(roundTrip.has_value(), "MassDeleteActorX64Packet should round trip");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::MassDeleteActorX64), "MassDeleteActorX64Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == bahamut::protocol::map::kMassDeleteActorX64PayloadSize, "MassDeleteActorX64Packet should use 320-byte payload");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 0), "MassDeleteActorX64Packet payload should be zeroed when empty");
}

TEST_CASE("Mass delete actor X16 packet truncates an oversized body", "[common][zone-in-packet]")
{
    std::array<std::uint32_t, 32> oversized{};
    for (std::size_t index = 0; index < oversized.size(); ++index)
    {
        oversized[index] = static_cast<std::uint32_t>(0x500 + index);
    }

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildMassDeleteActorX16Packet(0x100, oversized);
    BAHAMUT_REQUIRE(packet.has_value(), "MassDeleteActorX16Packet should accept oversized input");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);

    BAHAMUT_REQUIRE(roundTrip.has_value(), "oversized X16 should round trip");
    BAHAMUT_REQUIRE(ReadUInt32At(*roundTrip, (bahamut::protocol::map::kMassDeleteActorX16Capacity - 1) * 4) == 0x500 + bahamut::protocol::map::kMassDeleteActorX16Capacity - 1, "MassDeleteActorX16Packet should write last in-capacity slot");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, bahamut::protocol::map::kMassDeleteActorX16Capacity * 4), "MassDeleteActorX16Packet should not write past capacity");
}

TEST_CASE("Unknown 0xE2 packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildUnknown0xE2Packet(0x100, 0x2);
    BAHAMUT_REQUIRE(packet.has_value(), "_0xE2Packet should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "_0xE2Packet should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "_0xE2Packet should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "_0xE2Packet should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::Unknown0xE2), "_0xE2Packet should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload[0] == 0x2, "_0xE2Packet should preserve value");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 1), "_0xE2Packet should zero unused payload");
}

TEST_CASE("Set actor is zoning packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildChangeShadowActorFlagPacket(0x100, true);
    BAHAMUT_REQUIRE(packet.has_value(), "SetActorIsZoningPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetActorIsZoningPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetActorIsZoningPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetActorIsZoningPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::ChangeShadowActorFlag), "SetActorIsZoningPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload[0] == 1, "SetActorIsZoningPacket should preserve dim flag");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 1), "SetActorIsZoningPacket should zero unused payload");
}

TEST_CASE("Set Dalamud packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetDalamudPacket(0x100, 200);
    BAHAMUT_REQUIRE(packet.has_value(), "SetDalamudPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetDalamudPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint32_t>  level = reader.ReadUInt32();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetDalamudPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetDalamudPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetDalamud), "SetDalamudPacket should use opcode");
    BAHAMUT_REQUIRE((level.has_value() && *level == 200), "SetDalamudPacket should write the unsigned level zero-extended");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 4), "SetDalamudPacket should zero unused payload");
}

TEST_CASE("Set music packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetMusicPacket(0x100, 64, 1);
    BAHAMUT_REQUIRE(packet.has_value(), "SetMusicPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetMusicPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint64_t>  combined = reader.ReadUInt64();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetMusicPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0, "SetMusicPacket should preserve zero source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetMusic), "SetMusicPacket should use opcode");
    BAHAMUT_REQUIRE((combined.has_value() && *combined == 0x00010040), "SetMusicPacket should pack music id and mode");
}

TEST_CASE("Set music packet writes the mode as one byte and rejects wider modes", "[common][zone-in-packet]")
{
    for (const std::uint16_t mode : std::initializer_list<std::uint16_t>{ 0, 1, 4, 255 })
    {
        const auto packet = bahamut::protocol::map::BuildSetMusicPacket(0x100, 65535, mode);
        REQUIRE(packet.has_value());
        const auto roundTrip = RoundTrip(*packet);
        REQUIRE(roundTrip.has_value());
        REQUIRE(roundTrip->payload.size() >= 3);
        CHECK(roundTrip->payload[0] == 0xFF);
        CHECK(roundTrip->payload[1] == 0xFF);
        CHECK(roundTrip->payload[2] == mode);
        CHECK(PayloadTailIsZero(*roundTrip, 3));
    }
    CHECK_FALSE(bahamut::protocol::map::BuildSetMusicPacket(0x100, 64, 256).has_value());
    CHECK_FALSE(bahamut::protocol::map::BuildSetMusicPacket(0x100, 64, 65535).has_value());
}

TEST_CASE("Set weather packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetWeatherPacket(
            0x100,
            bahamut::protocol::map::kSetWeatherClear,
            bahamut::protocol::map::kSetWeatherTransitionImmediate);
    BAHAMUT_REQUIRE(packet.has_value(), "SetWeatherPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetWeatherPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint64_t>  combined = reader.ReadUInt64();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "SetWeatherPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0, "SetWeatherPacket should preserve zero source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetWeather), "SetWeatherPacket should use opcode");
    BAHAMUT_REQUIRE((combined.has_value() && *combined == 0x00011F41), "SetWeatherPacket should pack weather id and transition");
}

TEST_CASE("Set weather packet preserves custom weather ids", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetWeatherPacket(
            0x100,
            bahamut::protocol::map::kSetWeatherDalamudThunder,
            25);
    BAHAMUT_REQUIRE(packet.has_value(), "SetWeatherPacket custom weather should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetWeatherPacket custom weather should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint64_t>  combined = reader.ReadUInt64();
    const std::uint64_t           expected =
        static_cast<std::uint64_t>(bahamut::protocol::map::kSetWeatherDalamudThunder) | (static_cast<std::uint64_t>(25) << 16);

    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0, "SetWeatherPacket custom weather should preserve zero source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetWeather), "SetWeatherPacket custom weather should use opcode");
    BAHAMUT_REQUIRE((combined.has_value() && *combined == expected), "SetWeatherPacket custom weather should pack sourced weather id and transition");
}

TEST_CASE("Weather packet rejects over-wide fields", "[common][zone-in-packet]")
{
    using bahamut::protocol::map::BuildSetWeatherPacket;
    CHECK_FALSE(BuildSetWeatherPacket(0x100, 65536U, 5U).has_value());
    CHECK_FALSE(BuildSetWeatherPacket(0x100, 8007U, 256U).has_value());
    CHECK_FALSE(BuildSetWeatherPacket(0x100, 8007U, 65536U).has_value());
    const auto maximum = BuildSetWeatherPacket(0x100, 65535U, 255U);
    REQUIRE(maximum.has_value());
    const std::vector<std::uint8_t> expected{ 0xff, 0xff, 0xff, 0, 0, 0, 0, 0 };
    CHECK(maximum->payload == expected);
    const auto publicRain = BuildSetWeatherPacket(0x100, 8007U, 5U);
    REQUIRE(publicRain.has_value());
    const std::vector<std::uint8_t> rainBytes{ 0x47, 0x1f, 5, 0, 0, 0, 0, 0 };
    CHECK(publicRain->payload == rainBytes);
}

TEST_CASE("Set map packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildSetMapPacket(0x100, 101, 0x500);
    BAHAMUT_REQUIRE(packet.has_value(), "SetMapPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "SetMapPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint32_t>  regionId   = reader.ReadUInt32();
    std::optional<std::uint32_t>  zoneId     = reader.ReadUInt32();
    std::optional<std::uint32_t>  fixedValue = reader.ReadUInt32();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x30, "SetMapPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "SetMapPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::SetMap), "SetMapPacket should use opcode");
    BAHAMUT_REQUIRE((regionId.has_value() && *regionId == 101), "SetMapPacket should preserve region id");
    BAHAMUT_REQUIRE((zoneId.has_value() && *zoneId == 0x500), "SetMapPacket should preserve zone id");
    BAHAMUT_REQUIRE((fixedValue.has_value() && *fixedValue == bahamut::protocol::map::kSetMapFixedValue), "SetMapPacket should preserve fixed value");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 12), "SetMapPacket should zero unused payload");
}

// Golden wire vectors, verbatim from retail s2c 0x0005 samples
// (retail derived/payload_samples.json, samples/s2c/0x0005): bytes this
// codebase did not produce, so a matched builder and parser change cannot pass.
TEST_CASE("Set map packet matches the retail bytes", "[common][zone-in-packet]")
{
    struct RetailSample
    {
        std::string_view             capture;
        std::uint32_t                regionId;
        std::uint32_t                zoneId;
        std::uint32_t                timestamp;
        std::array<std::uint8_t, 32> bytes;
    };

    const std::array<RetailSample, 2> samples{
        RetailSample{
            "from_gridania_to_blackshroud.pcapng",
            0x67,
            0x96,
            0x50e0ea81,
            { 0x14, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x81, 0xea, 0xe0, 0x50, 0x00, 0x00, 0x00, 0x00, 0x67, 0x00, 0x00, 0x00, 0x96, 0x00, 0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },
        RetailSample{
            "return_to_inn.pcapng",
            0xd1,
            0xf4,
            0x50e0ede1,
            { 0x14, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0xe1, 0xed, 0xe0, 0x50, 0x00, 0x00, 0x00, 0x00, 0xd1, 0x00, 0x00, 0x00, 0xf4, 0x00, 0x00, 0x00, 0x28, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },
    };

    for (const RetailSample& sample : samples)
    {
        std::optional<bahamut::protocol::SubPacket> packet =
            bahamut::protocol::map::BuildSetMapPacket(
                0x100,
                sample.regionId,
                sample.zoneId,
                sample.timestamp);
        BAHAMUT_REQUIRE(packet.has_value(), "SetMapPacket retail vector should build");

        std::optional<std::vector<std::uint8_t>> bytes =
            bahamut::protocol::SerializeSubPacket(*packet);
        BAHAMUT_REQUIRE((bytes.has_value() && bytes->size() == 0x30), "SetMapPacket retail vector should serialize to 48 bytes");

        const bool matches = std::equal(
            sample.bytes.begin(),
            sample.bytes.end(),
            bytes->begin() + bahamut::protocol::kSubPacketHeaderSize);
        INFO("  capture: " << sample.capture);
        BAHAMUT_REQUIRE(matches, "SetMapPacket should match the retail wire bytes");
    }
}

TEST_CASE("Inventory begin change packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildInventoryBeginChangePacket(0x100, true, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "InventoryBeginChangePacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "InventoryBeginChangePacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "InventoryBeginChangePacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "InventoryBeginChangePacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::InventoryBeginChange), "InventoryBeginChangePacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "InventoryBeginChangePacket should preserve timestamp");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "InventoryBeginChangePacket should use eight-byte payload");
    BAHAMUT_REQUIRE(roundTrip->payload[0] == 2, "InventoryBeginChangePacket should preserve clear-item-package flag");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 1), "InventoryBeginChangePacket should zero unused payload");
}

TEST_CASE("Inventory begin change packet round-trips without clear", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildInventoryBeginChangePacket(0x100);
    BAHAMUT_REQUIRE(packet.has_value(), "InventoryBeginChangePacket without clear should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "InventoryBeginChangePacket without clear should round trip");

    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::InventoryBeginChange), "InventoryBeginChangePacket without clear should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload[0] == 0, "InventoryBeginChangePacket without clear should default flag to zero");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 1), "InventoryBeginChangePacket without clear should zero unused payload");
}

TEST_CASE("Inventory set begin packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildInventorySetBeginPacket(0x100, 200, 0, 1234);
    BAHAMUT_REQUIRE(packet.has_value(), "InventorySetBeginPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "InventorySetBeginPacket should round trip");

    bahamut::protocol::ByteReader reader(roundTrip->payload);
    std::optional<std::uint32_t>  sourceActorId = reader.ReadUInt32();
    std::optional<std::uint16_t>  capacity      = reader.ReadUInt16();
    std::optional<std::uint16_t>  packageId     = reader.ReadUInt16();

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "InventorySetBeginPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "InventorySetBeginPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::InventorySetBegin), "InventorySetBeginPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->gameMessage->timestamp == 1234, "InventorySetBeginPacket should preserve timestamp");
    BAHAMUT_REQUIRE((sourceActorId.has_value() && *sourceActorId == 0x100), "InventorySetBeginPacket should write source actor in payload");
    BAHAMUT_REQUIRE((capacity.has_value() && *capacity == 200), "InventorySetBeginPacket should write package capacity");
    BAHAMUT_REQUIRE((packageId.has_value() && *packageId == 0), "InventorySetBeginPacket should write package id");
}

TEST_CASE("Inventory set end packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildInventorySetEndPacket(0x100);
    BAHAMUT_REQUIRE(packet.has_value(), "InventorySetEndPacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "InventorySetEndPacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "InventorySetEndPacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "InventorySetEndPacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::InventorySetEnd), "InventorySetEndPacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "InventorySetEndPacket should use eight-byte payload");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 0), "InventorySetEndPacket payload should be zeroed");
}

TEST_CASE("Inventory end change packet round-trips", "[common][zone-in-packet]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::protocol::map::BuildInventoryEndChangePacket(0x100);
    BAHAMUT_REQUIRE(packet.has_value(), "InventoryEndChangePacket should build");

    std::optional<bahamut::protocol::SubPacket> roundTrip = RoundTrip(*packet);
    BAHAMUT_REQUIRE(roundTrip.has_value(), "InventoryEndChangePacket should round trip");

    BAHAMUT_REQUIRE(roundTrip->header.subpacketSize == 0x28, "InventoryEndChangePacket should use packet size");
    BAHAMUT_REQUIRE(roundTrip->header.sourceId == 0x100, "InventoryEndChangePacket should preserve source actor");
    BAHAMUT_REQUIRE(HasOpcode(*roundTrip, bahamut::protocol::MapServerOpcode::InventoryEndChange), "InventoryEndChangePacket should use opcode");
    BAHAMUT_REQUIRE(roundTrip->payload.size() == 0x08, "InventoryEndChangePacket should use eight-byte payload");
    BAHAMUT_REQUIRE(PayloadTailIsZero(*roundTrip, 0), "InventoryEndChangePacket payload should be zeroed");
}

} // namespace
