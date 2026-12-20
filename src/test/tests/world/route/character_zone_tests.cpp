#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "common/db/keyed_fake_database.h"
#include "harness/require.h"
#include "protocol/base_packet.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "route/character_zone.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedKeyedFakeDatabase;

const std::vector<std::string> kCharacterZoneColumns = {
    "current_zone_id", "destination_zone_id", "name", "current_active_linkshell"
};

Row CharacterZoneRow(std::int64_t currentZoneId, std::int64_t destinationZoneId)
{
    return Row{ currentZoneId, destinationZoneId, std::string("Test Test"), std::string("Bahamut") };
}

const std::vector<std::string> kCharacterJailColumns = { "zone_id" };

void RegisterNoJailRow(bahamut::db::testing::ScopedKeyedFakeDatabase& fake)
{
    fake.db.onSelect(std::string(bahamut::world::kLoadCharacterJailSql), kCharacterJailColumns, {});
}

std::optional<std::vector<std::uint8_t>> MakeSessionIdRequestBytes(std::uint32_t sessionId)
{
    std::vector<std::uint8_t> payload(0x20, 0);
    std::string               digits = std::to_string(sessionId);
    if (digits.size() > 12)
    {
        return std::nullopt;
    }

    digits.insert(digits.begin(), 12 - digits.size(), '0');
    std::copy(digits.begin(), digits.end(), payload.begin() + 0x04);

    std::optional<bahamut::protocol::SubPacket> sessionFrame = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
        0,
        payload);
    if (!sessionFrame.has_value())
    {
        return std::nullopt;
    }

    std::vector<bahamut::protocol::SubPacket>    subPackets{ *sessionFrame };
    std::optional<bahamut::protocol::BasePacket> packet = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Zone,
        true,
        subPackets,
        11);
    if (!packet.has_value())
    {
        return std::nullopt;
    }

    return bahamut::protocol::SerializeBasePacket(*packet);
}

TEST_CASE("Character zone load maps a success row", "[world][character-zone]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::world::kLoadCharacterZoneSql),
        kCharacterZoneColumns,
        { CharacterZoneRow(184, 166) });
    RegisterNoJailRow(fake);

    bahamut::world::CharacterZoneLoadResult result = bahamut::world::LoadCharacterZone(0x4200);

    BAHAMUT_REQUIRE(result.Succeeded(), "character zone load should succeed for a matching row");
    BAHAMUT_REQUIRE((result.zone.has_value() && result.zone->currentZoneId == 184), "character zone load should map current_zone_id");
    BAHAMUT_REQUIRE((result.zone.has_value() && result.zone->destinationZoneId == 166), "character zone load should map destination_zone_id");
    BAHAMUT_REQUIRE((result.zone.has_value() && result.zone->name == "Test Test" && result.zone->activeLinkshellName == "Bahamut"), "character zone load should map the social profile");
    BAHAMUT_REQUIRE((fake.db.calls.size() == 2 && fake.db.calls[0].query == std::string(bahamut::world::kLoadCharacterZoneSql) && fake.db.calls[1].query == std::string(bahamut::world::kLoadCharacterJailSql)), "character zone load should issue zone and jail queries");
}

TEST_CASE("Character zone load returns NotFound for a missing row", "[world][character-zone]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(std::string(bahamut::world::kLoadCharacterZoneSql), kCharacterZoneColumns, {});

    bahamut::world::CharacterZoneLoadResult result = bahamut::world::LoadCharacterZone(0x4200);

    BAHAMUT_REQUIRE(!result.Succeeded(), "character zone load with no row should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::CharacterZoneRepositoryError::NotFound, "character zone load with no row should report NotFound");
}

TEST_CASE("Character zone load returns QueryFailed for a failed query", "[world][character-zone]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onFailure(std::string(bahamut::world::kLoadCharacterZoneSql), 0);

    bahamut::world::CharacterZoneLoadResult result = bahamut::world::LoadCharacterZone(0x4200);

    BAHAMUT_REQUIRE(!result.Succeeded(), "character zone load failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::CharacterZoneRepositoryError::QueryFailed, "character zone load failure should report QueryFailed");
}

TEST_CASE("Character zone load returns InvalidRow for an invalid row", "[world][character-zone]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::world::kLoadCharacterZoneSql),
        kCharacterZoneColumns,
        { Row{ std::monostate{}, static_cast<std::int64_t>(166), std::string("Test Test"), std::string() } });

    bahamut::world::CharacterZoneLoadResult result = bahamut::world::LoadCharacterZone(0x4200);

    BAHAMUT_REQUIRE(!result.Succeeded(), "character zone load with a null current zone should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::world::CharacterZoneRepositoryError::InvalidRow, "character zone load with a null current zone should report InvalidRow");
}

TEST_CASE("Character zone load returns QueryFailed when the jail query fails", "[world][character-zone]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::world::kLoadCharacterZoneSql),
        kCharacterZoneColumns,
        { CharacterZoneRow(184, 0) });
    fake.db.onFailure(std::string(bahamut::world::kLoadCharacterJailSql), 0);

    bahamut::world::CharacterZoneLoadResult result = bahamut::world::LoadCharacterZone(0x4200);
    BAHAMUT_REQUIRE(!result.Succeeded(), "failed jail status query should fail closed");
    BAHAMUT_REQUIRE(result.error == bahamut::world::CharacterZoneRepositoryError::QueryFailed, "failed jail status query should report QueryFailed");
}

TEST_CASE("Character zone load marks a jailed row with jail status", "[world][character-zone]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::world::kLoadCharacterZoneSql),
        kCharacterZoneColumns,
        { CharacterZoneRow(184, 166) });
    fake.db.onSelect(
        std::string(bahamut::world::kLoadCharacterJailSql),
        kCharacterJailColumns,
        { Row{ static_cast<std::int64_t>(184) } });

    bahamut::world::CharacterZoneLoadResult result = bahamut::world::LoadCharacterZone(0x4200);
    BAHAMUT_REQUIRE((result.Succeeded() && result.zone.has_value() && result.zone->jailed), "a jail origin row should mark the character jailed");
    BAHAMUT_REQUIRE(result.zone->EffectiveZoneId() == 166, "jail status should remain separate from the stored effective zone");
}

TEST_CASE("World request zone resolution routes a jailed character to jail", "[world][character-zone]")
{
    std::optional<std::vector<std::uint8_t>> bytes = MakeSessionIdRequestBytes(0x4200);
    BAHAMUT_REQUIRE(bytes.has_value(), "jailed resolver session-ID base packet should build");

    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::world::kLoadCharacterZoneSql),
        kCharacterZoneColumns,
        { CharacterZoneRow(184, 166) });
    fake.db.onSelect(
        std::string(bahamut::world::kLoadCharacterJailSql),
        kCharacterJailColumns,
        { Row{ static_cast<std::int64_t>(184) } });

    bahamut::world::WorldRequestZoneResolveResult result =
        bahamut::world::ResolveWorldRequestCurrentZoneId(*bytes, 166, true);
    BAHAMUT_REQUIRE(result.Resolved(), "jailed resolver should resolve the request");
    BAHAMUT_REQUIRE(result.zoneId == 177, "jailed resolver should route login to zone 177");
}

TEST_CASE("World request zone resolution falls back when the resolver is unavailable", "[world][character-zone]")
{
    std::optional<std::vector<std::uint8_t>> bytes = MakeSessionIdRequestBytes(0x4200);
    BAHAMUT_REQUIRE(bytes.has_value(), "resolver-unavailable session-ID base packet should build");

    bahamut::world::WorldRequestZoneResolveResult result =
        bahamut::world::ResolveWorldRequestCurrentZoneId(*bytes, 166, /*characterZoneResolverAvailable=*/false);

    BAHAMUT_REQUIRE(result.status == bahamut::world::WorldRequestZoneResolveStatus::FallbackNoRepository, "an unavailable character zone resolver should fall back to FallbackNoRepository");
    BAHAMUT_REQUIRE(result.zoneId == 166, "the fallback zone id should be preserved");
    BAHAMUT_REQUIRE(result.sessionId == 0x4200, "the session-ID frame's session id should still be reported");
}

} // namespace
