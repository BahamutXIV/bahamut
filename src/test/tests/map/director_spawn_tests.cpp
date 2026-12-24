#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "director/director_spawn.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/opcodes.h"

namespace
{

std::uint16_t ReadUInt16At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    return static_cast<std::uint16_t>(
        payload[offset] | (static_cast<std::uint16_t>(payload[offset + 1]) << 8));
}

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value)
{
    if (offset + value.size() > packet.payload.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (packet.payload[offset + index] != static_cast<std::uint8_t>(value[index]))
        {
            return false;
        }
    }

    return true;
}

TEST_CASE("Director spawn plan orders spawn packets then init then event status enables", "[map][director-spawn]")
{
    bahamut::map::DirectorSpawnDefinition director;
    director.actorId    = 0x60000000;
    director.directorId = 0;
    director.zoneId     = 23001;
    director.zoneName   = "sea0Field01";
    director.scriptPath = "OpeningDirector";

    bahamut::map::DirectorSpawnPlan plan =
        bahamut::map::BuildDirectorSpawnAndInitPlan(director);
    BAHAMUT_REQUIRE(plan.Succeeded(), "director spawn and init plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 11, "director spawn and init plan should include spawn and init without event-status enables");

    BAHAMUT_REQUIRE(plan.entries[0].kind == bahamut::map::DirectorSpawnEntryKind::AddActorPacket, "director spawn should start with AddActor");
    BAHAMUT_REQUIRE((plan.entries[0].HasPacket() && HasOpcode(*plan.entries[0].packet, bahamut::protocol::MapServerOpcode::AddActor)), "director spawn should build AddActor");
    BAHAMUT_REQUIRE(plan.entries[1].kind == bahamut::map::DirectorSpawnEntryKind::ActorEventConditionPacket, "director spawn should insert noticeEvent after AddActor");
    BAHAMUT_REQUIRE(plan.entries[1].actorEventConditionKind == bahamut::map::ActorEventConditionEntryKind::SetNoticeEventConditionPacket, "director notice condition should preserve condition kind");
    BAHAMUT_REQUIRE(plan.entries[1].conditionName == "noticeEvent", "director spawn should preserve noticeEvent condition");
    BAHAMUT_REQUIRE(plan.entries[2].conditionName == "noticeRequest", "director spawn should preserve noticeRequest condition");
    BAHAMUT_REQUIRE(plan.entries[3].conditionName == "reqForChild", "director spawn should preserve reqForChild condition");
    BAHAMUT_REQUIRE(plan.entries[4].kind == bahamut::map::DirectorSpawnEntryKind::SetActorSpeedPacket, "director spawn should send speed after event conditions");
    bahamut::protocol::ByteReader speedFooter(std::span<const std::uint8_t>(plan.entries[4].packet->payload).subspan(0x80));
    BAHAMUT_REQUIRE(speedFooter.ReadUInt32() == std::optional<std::uint32_t>(1U), "director should list one speed slot");
    BAHAMUT_REQUIRE(plan.entries[5].kind == bahamut::map::DirectorSpawnEntryKind::SetActorPositionPacket, "director spawn should send position after speed");
    BAHAMUT_REQUIRE(plan.entries[9].kind == bahamut::map::DirectorSpawnEntryKind::ActorInstantiatePacket, "director spawn should finish spawn with ActorInstantiate");
    BAHAMUT_REQUIRE(plan.entries[10].kind == bahamut::map::DirectorSpawnEntryKind::SetActorPropertyPacket, "director init should follow spawn packets");
    BAHAMUT_REQUIRE((plan.entries[10].HasPacket() && HasOpcode(*plan.entries[10].packet, bahamut::protocol::MapServerOpcode::SetActorProperty)), "director init should build SetActorProperty");
    BAHAMUT_REQUIRE(plan.entries[10].packet->payload.size() == bahamut::protocol::map::kSetActorPropertyPayloadSize, "director init should use SetActorProperty payload size");
    BAHAMUT_REQUIRE(plan.entries[10].packet->payload[0] == 7, "director init should write empty _init running byte total");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[10].packet, 2, "/_init"), "director init should target /_init");
    BAHAMUT_REQUIRE((plan.entries[10].kind == bahamut::map::DirectorSpawnEntryKind::SetActorPropertyPacket), "director plan should end with the /_init property packet");
}

TEST_CASE("Director actor name truncates the class portion on a long zone name", "[map][director-spawn]")
{
    const std::string longZone = "aVeryLongZoneNameExceeding20";
    const std::string name     = bahamut::map::BuildDirectorActorName(
        "PopulaceStandard", longZone, 0, 100, false, 0);

    BAHAMUT_REQUIRE(!name.empty(), "director actor name should build");
    BAHAMUT_REQUIRE(name.front() == '_', "an over-budget zone name should truncate the class portion to empty");
    BAHAMUT_REQUIRE(name.rfind("_" + longZone + "_", 0) == 0, "the zone name should follow the empty class portion");
}

TEST_CASE("Director spawn in a private area writes the script bind params", "[map][director-spawn]")
{
    bahamut::map::DirectorSpawnDefinition director;
    director.actorId         = 0x60000000;
    director.directorId      = 3;
    director.zoneId          = 193;
    director.privateAreaType = 1;
    director.zoneName        = "sea1Field01";
    director.scriptPath      = "Quest/QuestDirectorMan0u001";
    director.isPrivateArea   = true;

    bahamut::map::DirectorSpawnPlan plan = bahamut::map::BuildDirectorSpawnPlan(director);
    BAHAMUT_REQUIRE(plan.Succeeded(), "private-area director spawn should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 10, "private-area director spawn should build spawn packets only");

    const bahamut::protocol::SubPacket& position    = *plan.entries[5].packet;
    const bahamut::protocol::SubPacket& instantiate = *plan.entries[9].packet;

    BAHAMUT_REQUIRE(HasOpcode(position, bahamut::protocol::MapServerOpcode::SetActorPosition), "director position should use SetActorPosition");
    BAHAMUT_REQUIRE(ReadUInt16At(position.payload, 0x24) == bahamut::protocol::map::kSetActorPositionSpawnTypeImmediate, "director position should use immediate spawn type");
    BAHAMUT_REQUIRE(HasOpcode(instantiate, bahamut::protocol::MapServerOpcode::ActorInstantiate), "director spawn should build ActorInstantiate");
    BAHAMUT_REQUIRE(PayloadMatchesString(instantiate, 0x04, "questDirect_sea1Fld0P_03@0C101"), "director actor name should use abbreviated class and zone");
    BAHAMUT_REQUIRE(PayloadMatchesString(instantiate, 0x24, "QuestDirectorMan0u001"), "director instantiate should write class name");
    BAHAMUT_REQUIRE(instantiate.payload[0x44] == 0x02, "director script bind should start with a Lua string");
    BAHAMUT_REQUIRE(PayloadMatchesString(instantiate, 0x45, "/Director/Quest/QuestDirectorMan0u001"), "director script bind should write class path");
    BAHAMUT_REQUIRE(instantiate.payload[0x45 + 37] == 0x00, "director script bind class path should be null terminated");
    BAHAMUT_REQUIRE((instantiate.payload[0x45 + 38] == 0x04 && instantiate.payload[0x45 + 39] == 0x04 && instantiate.payload[0x45 + 40] == 0x04 && instantiate.payload[0x45 + 41] == 0x04 && instantiate.payload[0x45 + 42] == 0x04), "director script bind should include five false params");
    BAHAMUT_REQUIRE(instantiate.payload[0x45 + 43] == bahamut::protocol::game::support::LUA_PARAM_END, "director script bind should terminate params");
}

} // namespace

TEST_CASE("Director script bind init params encode the class path as a typed Lua stream", "[map][director-spawn]")
{
    const std::vector<std::uint8_t> expected = {
        0x02, '/', 'D', 0x00, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0F
    };
    CHECK(bahamut::map::BuildDirectorScriptBindInitParams("/D") == expected);
}

TEST_CASE("Director Guildleve aetheryte location table matches the 118 expected locations", "[map][director-spawn]")
{
    const auto table = bahamut::map::GuildleveAetheryteLocationTable();
    CHECK(table.size() == 118);
    std::size_t groups[8] = {};
    for (const auto& row : table)
    {
        REQUIRE(row.location >= 0);
        REQUIRE(row.location < 8);
        ++groups[row.location];
    }
    // Full expected mapping, sorted by id, so swapping any two rows fails.
    static constexpr bahamut::map::GuildleveAetheryteLocationRow kExpected[] = {
        { 1280000, 0 },
        { 1280001, 1 },
        { 1280002, 6 },
        { 1280003, 6 },
        { 1280004, 6 },
        { 1280005, 6 },
        { 1280006, 6 },
        { 1280007, 6 },
        { 1280008, 6 },
        { 1280009, 6 },
        { 1280010, 6 },
        { 1280011, 6 },
        { 1280012, 6 },
        { 1280013, 6 },
        { 1280014, 6 },
        { 1280015, 6 },
        { 1280016, 6 },
        { 1280017, 6 },
        { 1280018, 7 },
        { 1280019, 7 },
        { 1280020, 7 },
        { 1280021, 7 },
        { 1280022, 7 },
        { 1280023, 7 },
        { 1280031, 1 },
        { 1280032, 6 },
        { 1280033, 6 },
        { 1280034, 6 },
        { 1280035, 6 },
        { 1280036, 6 },
        { 1280037, 6 },
        { 1280038, 6 },
        { 1280039, 6 },
        { 1280040, 6 },
        { 1280041, 6 },
        { 1280042, 6 },
        { 1280043, 6 },
        { 1280044, 6 },
        { 1280045, 6 },
        { 1280046, 6 },
        { 1280047, 6 },
        { 1280048, 6 },
        { 1280049, 6 },
        { 1280050, 6 },
        { 1280051, 7 },
        { 1280052, 7 },
        { 1280053, 7 },
        { 1280054, 7 },
        { 1280055, 7 },
        { 1280056, 7 },
        { 1280057, 6 },
        { 1280058, 6 },
        { 1280059, 6 },
        { 1280061, 1 },
        { 1280062, 6 },
        { 1280063, 6 },
        { 1280064, 6 },
        { 1280065, 6 },
        { 1280066, 6 },
        { 1280067, 6 },
        { 1280068, 6 },
        { 1280069, 6 },
        { 1280070, 6 },
        { 1280071, 6 },
        { 1280072, 6 },
        { 1280073, 6 },
        { 1280074, 6 },
        { 1280075, 6 },
        { 1280076, 6 },
        { 1280077, 6 },
        { 1280078, 6 },
        { 1280079, 6 },
        { 1280080, 6 },
        { 1280081, 6 },
        { 1280082, 7 },
        { 1280083, 7 },
        { 1280084, 7 },
        { 1280085, 7 },
        { 1280086, 7 },
        { 1280087, 7 },
        { 1280088, 6 },
        { 1280089, 6 },
        { 1280091, 1 },
        { 1280092, 6 },
        { 1280093, 6 },
        { 1280094, 6 },
        { 1280095, 6 },
        { 1280096, 6 },
        { 1280097, 6 },
        { 1280098, 6 },
        { 1280099, 6 },
        { 1280100, 6 },
        { 1280101, 6 },
        { 1280102, 6 },
        { 1280103, 6 },
        { 1280104, 6 },
        { 1280105, 6 },
        { 1280106, 6 },
        { 1280107, 6 },
        { 1280108, 6 },
        { 1280109, 6 },
        { 1280110, 6 },
        { 1280111, 7 },
        { 1280112, 7 },
        { 1280113, 7 },
        { 1280114, 7 },
        { 1280115, 7 },
        { 1280116, 7 },
        { 1280117, 6 },
        { 1280118, 6 },
        { 1280119, 6 },
        { 1280121, 6 },
        { 1280122, 6 },
        { 1280123, 6 },
        { 1280124, 6 },
        { 1280125, 6 },
        { 1280126, 6 },
        { 1280127, 6 },
    };
    REQUIRE(std::size(kExpected) == 118);
    for (const auto& expected : kExpected)
    {
        CHECK(bahamut::map::GuildleveAetheryteLocation(expected.aetheryteActorClassId) == expected.location);
    }
    CHECK(groups[6] == 89);
    CHECK(groups[7] == 24);
    CHECK(groups[1] == 4);
    CHECK(groups[0] == 1);
    CHECK(bahamut::map::GuildleveAetheryteLocation(1280067) == 6);
    CHECK(bahamut::map::GuildleveAetheryteLocation(1280020) == 7);
    CHECK(bahamut::map::GuildleveAetheryteLocation(1280091) == 1);
    CHECK(bahamut::map::GuildleveAetheryteLocation(1280000) == 0);
    CHECK_FALSE(bahamut::map::GuildleveAetheryteLocation(1).has_value());
}

TEST_CASE("Director init stream accepts 192 bytes and rejects 193", "[map][director-spawn]")
{
    // Stream bytes: tag, class path, NUL, five controls, END.
    static_assert(bahamut::map::kDirectorInitParamsMaxBytes == 192);
    const auto build = [](std::size_t streamBytes)
    {
        // "/Director/" + directories + "/C" gives the requested path length.
        const std::string                     scriptPath(streamBytes - 8 - 10 - 2, 'd');
        const std::string                     fullPath = scriptPath + "/C";
        bahamut::map::DirectorSpawnDefinition director;
        director.actorId    = 0x60000000;
        director.directorId = 1;
        director.zoneId     = 154;
        director.zoneName   = "sea0Field01";
        director.scriptPath = fullPath;
        return bahamut::map::BuildDirectorSpawnPlan(director).Succeeded();
    };
    CHECK(build(192));
    CHECK_FALSE(build(193));
}

TEST_CASE("Director Guildleve init tail matches the retail 12487 bytes and quest paths ignore it", "[map][director-spawn]")
{
    // Retail 12487 application bytes +0x44..+0x95 from
    // xivl-captures:studies/regional-guildleve-publisher-contract/README.md.
    std::vector<std::uint8_t> expected = { 0x02 };
    for (const char c : std::string_view{ "/Director/Guildleve/PrivateGLBattleOrbNormal" })
    {
        expected.push_back(static_cast<std::uint8_t>(c));
    }
    expected.push_back(0x00);
    REQUIRE(expected.size() == 0x72 - 0x44);
    expected.insert(expected.end(), { 0x04, 0x04, 0x04, 0x04, 0x04 });
    for (const std::uint32_t value : { 20005U, 12487U, 6U, 0U, 0U, 0U })
    {
        expected.insert(
            expected.end(),
            { 0x00,
              static_cast<std::uint8_t>(value >> 24),
              static_cast<std::uint8_t>(value >> 16),
              static_cast<std::uint8_t>(value >> 8),
              static_cast<std::uint8_t>(value) });
    }
    expected.push_back(0x0F);
    REQUIRE(expected.size() == 0x96 - 0x44);

    bahamut::map::DirectorSpawnDefinition director;
    director.actorId    = 0x45100D44;
    director.directorId = 3;
    director.zoneId     = 154;
    director.zoneName   = "sea0Field01";
    director.scriptPath = "Guildleve/PrivateGLBattleOrbNormal";
    director.guildleve  = bahamut::map::DirectorGuildleveInitArgs{ 20005, 12487, 6, 0, 0, 0 };

    const bahamut::map::DirectorSpawnPlan plan = bahamut::map::BuildDirectorSpawnPlan(director);
    REQUIRE(plan.Succeeded());
    const auto& payload = plan.entries[9].packet->payload;
    REQUIRE(payload.size() >= 0x44 + expected.size());
    CHECK(std::vector<std::uint8_t>(payload.begin() + 0x44, payload.begin() + 0x44 + expected.size()) == expected);

    // A non-Guildleve path ignores the Guildleve inputs.
    director.scriptPath                         = "Quest/QuestDirectorMan0u001";
    const bahamut::map::DirectorSpawnPlan quest = bahamut::map::BuildDirectorSpawnPlan(director);
    REQUIRE(quest.Succeeded());
    const auto& questPayload = quest.entries[9].packet->payload;
    CHECK(questPayload[0x45 + 43] == bahamut::protocol::game::support::LUA_PARAM_END);
}

TEST_CASE("Guildleve field Director binds a client class", "[map][director-spawn]")
{
    bahamut::map::DirectorSpawnDefinition director;
    director.actorId    = 0x64B00003;
    director.directorId = 3;
    director.zoneId     = 150;
    director.zoneName   = "fst0Field01";
    director.scriptPath = "Guildleve/GuildleveContentArea";

    const bahamut::map::DirectorSpawnPlan plan = bahamut::map::BuildDirectorSpawnPlan(director);
    REQUIRE(plan.Succeeded());
    const auto&       payload = plan.entries.back().packet->payload;
    const std::string text(payload.begin(), payload.end());
    CHECK(text.find("/Director/Quest/QuestDirectorMan0g001") != std::string::npos);
    CHECK(text.find("GuildleveContentArea") == std::string::npos);
}
