#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "actor/system_actor_spawn.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/opcodes.h"

namespace
{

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

std::optional<float> ReadFloat32At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(
        std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadFloat32();
}

std::optional<std::uint8_t> ReadLuaParamTypeAt(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::size_t                         targetIndex)
{
    std::size_t paramIndex = 0;
    while (offset < packet.payload.size())
    {
        const std::uint8_t type = packet.payload[offset++];
        if (type == bahamut::protocol::game::support::LUA_PARAM_END)
        {
            return std::nullopt;
        }
        if (paramIndex++ == targetIndex)
        {
            return type;
        }

        if (type == bahamut::protocol::game::support::LUA_PARAM_STRING)
        {
            while (offset < packet.payload.size() && packet.payload[offset++] != 0)
            {
            }
            continue;
        }

        std::optional<std::size_t> width =
            bahamut::protocol::game::support::LuaParamFixedWidth(type);
        if (!width.has_value() || offset + *width > packet.payload.size())
        {
            return std::nullopt;
        }
        offset += *width;
    }

    return std::nullopt;
}

TEST_CASE("System actor spawn inserts event conditions after AddActor", "[map][system-actor-spawn]")
{
    std::array<std::uint8_t, 1>        initParams{ bahamut::protocol::game::support::LUA_PARAM_END };
    bahamut::map::ActorEventConditions conditions;
    conditions.talkEventConditions.push_back({ 4, 0, "talkEvent" });
    conditions.noticeEventConditions.push_back({ 0x0E, 0x01, "noticeEvent" });

    bahamut::map::SystemActorSpawnDefinition actor;
    actor.actorId         = 0x777;
    actor.actorName       = "npcActor";
    actor.displayName     = "Npc Actor";
    actor.className       = "PopulaceStandard";
    actor.initParams      = std::span<const std::uint8_t>(initParams);
    actor.eventConditions = &conditions;

    bahamut::map::SystemActorSpawnPlan plan = bahamut::map::BuildSystemActorSpawnPlan(actor);
    BAHAMUT_REQUIRE(plan.Succeeded(), "system actor spawn with event conditions should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 9, "system actor spawn should include base packets plus event conditions");

    BAHAMUT_REQUIRE(plan.entries[0].kind == bahamut::map::SystemActorSpawnEntryKind::AddActorPacket, "system actor spawn should start with AddActor");
    BAHAMUT_REQUIRE((plan.entries[0].HasPacket() && HasOpcode(*plan.entries[0].packet, bahamut::protocol::MapServerOpcode::AddActor)), "system actor spawn should build AddActor first");
    BAHAMUT_REQUIRE(plan.entries[1].kind == bahamut::map::SystemActorSpawnEntryKind::ActorEventConditionPacket, "system actor spawn should insert event condition after AddActor");
    BAHAMUT_REQUIRE(plan.entries[1].actorEventConditionKind == bahamut::map::ActorEventConditionEntryKind::SetTalkEventConditionPacket, "system actor spawn should preserve talk event condition kind");
    BAHAMUT_REQUIRE((plan.entries[1].HasPacket() && HasOpcode(*plan.entries[1].packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition)), "system actor spawn should build talk event condition packet");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[1].packet, 2, "talkEvent"), "system actor spawn should preserve talk condition name");
    BAHAMUT_REQUIRE(plan.entries[2].kind == bahamut::map::SystemActorSpawnEntryKind::ActorEventConditionPacket, "system actor spawn should insert second event condition before speed");
    BAHAMUT_REQUIRE(plan.entries[2].actorEventConditionKind == bahamut::map::ActorEventConditionEntryKind::SetNoticeEventConditionPacket, "system actor spawn should preserve notice event condition kind");
    BAHAMUT_REQUIRE((plan.entries[2].HasPacket() && HasOpcode(*plan.entries[2].packet, bahamut::protocol::MapServerOpcode::SetNoticeEventCondition)), "system actor spawn should build notice event condition packet");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[2].packet, 2, "noticeEvent"), "system actor spawn should preserve notice condition name");
    BAHAMUT_REQUIRE(plan.entries[3].kind == bahamut::map::SystemActorSpawnEntryKind::SetActorSpeedPacket, "system actor spawn should send speed after event conditions");
    BAHAMUT_REQUIRE(plan.entries[8].kind == bahamut::map::SystemActorSpawnEntryKind::ActorInstantiatePacket, "system actor spawn should still finish with ActorInstantiate");
    BAHAMUT_REQUIRE((plan.entries[8].HasPacket() && HasOpcode(*plan.entries[8].packet, bahamut::protocol::MapServerOpcode::ActorInstantiate)), "system actor spawn should build ActorInstantiate last");
}

TEST_CASE("Area master spawn keeps the base system actor shape", "[map][system-actor-spawn]")
{
    bahamut::map::ZoneDefinition zone;
    zone.id        = 23001;
    zone.zoneName  = "sea0Field01";
    zone.classPath = "/Area/ZoneMasterSeaS0";

    bahamut::map::SystemActorSpawnPlan plan = bahamut::map::BuildAreaMasterSpawnPlan(zone);
    BAHAMUT_REQUIRE(plan.Succeeded(), "area master spawn should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 7, "area master spawn should keep base packet count");

    BAHAMUT_REQUIRE(plan.entries[0].kind == bahamut::map::SystemActorSpawnEntryKind::AddActorPacket, "area master spawn should start with AddActor");
    BAHAMUT_REQUIRE(plan.entries[1].kind == bahamut::map::SystemActorSpawnEntryKind::SetActorSpeedPacket, "area master spawn should not add event conditions by default");
    BAHAMUT_REQUIRE(plan.entries[6].kind == bahamut::map::SystemActorSpawnEntryKind::ActorInstantiatePacket, "area master spawn should finish with ActorInstantiate");
    BAHAMUT_REQUIRE((plan.entries[6].HasPacket() && HasOpcode(*plan.entries[6].packet, bahamut::protocol::MapServerOpcode::ActorInstantiate)), "area master spawn should build ActorInstantiate");
}

TEST_CASE("Area master spawn uses zero system actor speeds", "[map][system-actor-spawn]")
{
    bahamut::map::ZoneDefinition zone;
    zone.id        = 166;
    zone.zoneName  = "fst0Battle03";
    zone.classPath = "/Area/Zone/ZoneMasterBattleFstF0";

    bahamut::map::SystemActorSpawnPlan plan = bahamut::map::BuildAreaMasterSpawnPlan(zone);
    BAHAMUT_REQUIRE(plan.Succeeded(), "area master zero-speed spawn should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 7, "area master zero-speed spawn should keep base packet count");
    BAHAMUT_REQUIRE(plan.entries[1].HasPacket(), "area master zero-speed spawn should include speed packet");

    const bahamut::protocol::SubPacket& speed = *plan.entries[1].packet;
    BAHAMUT_REQUIRE(HasOpcode(speed, bahamut::protocol::MapServerOpcode::SetActorSpeed), "area master zero-speed spawn should use SetActorSpeed");
    BAHAMUT_REQUIRE(ReadFloat32At(speed, 0).value_or(1.0F) == 0.0F, "area master stop speed should mirror zero");
    BAHAMUT_REQUIRE(ReadFloat32At(speed, 8).value_or(1.0F) == 0.0F, "area master walk speed should mirror zero");
    BAHAMUT_REQUIRE(ReadFloat32At(speed, 16).value_or(1.0F) == 0.0F, "area master run speed should mirror zero");
    BAHAMUT_REQUIRE(ReadFloat32At(speed, 24).value_or(1.0F) == 0.0F, "area master active speed should mirror zero");
}

TEST_CASE("Area master spawn serializes the instance raid flag", "[map][system-actor-spawn]")
{
    bahamut::map::ZoneDefinition instanceRaid;
    instanceRaid.id             = 238;
    instanceRaid.zoneName       = "fst0Field04";
    instanceRaid.classPath      = "/Area/Zone/ZoneMasterFstF0";
    instanceRaid.isInstanceRaid = true;

    bahamut::map::ZoneDefinition publicZone = instanceRaid;
    publicZone.id                           = 128;
    publicZone.zoneName                     = "sea0Field01";
    publicZone.classPath                    = "/Area/Zone/ZoneMasterSeaS0";
    publicZone.isInstanceRaid               = false;

    bahamut::map::SystemActorSpawnPlan instancePlan =
        bahamut::map::BuildAreaMasterSpawnPlan(instanceRaid);
    bahamut::map::SystemActorSpawnPlan publicPlan =
        bahamut::map::BuildAreaMasterSpawnPlan(publicZone);
    BAHAMUT_REQUIRE(instancePlan.Succeeded(), "instance-raid area master spawn should succeed");
    BAHAMUT_REQUIRE(publicPlan.Succeeded(), "public area master spawn should succeed");
    BAHAMUT_REQUIRE(instancePlan.entries.size() == 7, "instance-raid area master should keep packet count");
    BAHAMUT_REQUIRE(publicPlan.entries.size() == 7, "public area master should keep packet count");
    BAHAMUT_REQUIRE(instancePlan.entries[6].HasPacket(), "instance-raid area master should instantiate");
    BAHAMUT_REQUIRE(publicPlan.entries[6].HasPacket(), "public area master should instantiate");

    constexpr std::size_t               kActorInstantiateInitParamsOffset = 0x44;
    constexpr std::size_t               kInstanceRaidParamIndex           = 13;
    const bahamut::protocol::SubPacket& instancePacket                    = *instancePlan.entries[6].packet;
    const bahamut::protocol::SubPacket& publicPacket                      = *publicPlan.entries[6].packet;
    std::optional<std::uint8_t>         instanceFlag                      = ReadLuaParamTypeAt(
        instancePacket,
        kActorInstantiateInitParamsOffset,
        kInstanceRaidParamIndex);
    std::optional<std::uint8_t> publicFlag = ReadLuaParamTypeAt(
        publicPacket,
        kActorInstantiateInitParamsOffset,
        kInstanceRaidParamIndex);

    BAHAMUT_REQUIRE(instanceFlag.has_value(), "instance-raid constructor flag should decode");
    BAHAMUT_REQUIRE(publicFlag.has_value(), "public constructor flag should decode");
    BAHAMUT_REQUIRE(*instanceFlag == bahamut::protocol::game::support::LUA_PARAM_TRUE, "instance-raid area master should serialize isInstanceRaid true");
    BAHAMUT_REQUIRE(*publicFlag == bahamut::protocol::game::support::LUA_PARAM_FALSE, "public area master should serialize isInstanceRaid false");
}

} // namespace

TEST_CASE("Debug actor spawn plan serializes its typed Lua init params", "[map][system-actor-spawn]")
{
    const auto plan = bahamut::map::BuildDebugActorSpawnPlan();
    REQUIRE(plan.Succeeded());
    REQUIRE(plan.entries.back().packet.has_value());
    const auto&                     payload  = plan.entries.back().packet->payload;
    const std::vector<std::uint8_t> expected = {
        0x02, '/', 'S', 'y', 's', 't', 'e', 'm', '/', 'D', 'e', 'b', 'u', 'g', '.', 'p', 'r', 'o', 'g', 0x00, 0x04, 0x04, 0x04, 0x04, 0x03, 0x00, 0x00, 0x00, 0xC5, 0x1F, 0x03, 0x03, 0x0F
    };
    REQUIRE(payload.size() >= 0x44 + expected.size());
    CHECK(std::equal(expected.begin(), expected.end(), payload.begin() + 0x44));
}

TEST_CASE("Area master actor ids and spawn packets match the captured wire identities", "[map][system-actor-spawn]")
{
    // Captured SetMap/ZoneMaster pairs, including two arrivals in territory 244.
    // Evidence: xivl-captures:studies/director-wire-identity/derived/zone-controller-identity.md
    constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 6> identities = { { { 244, 0x47A00001 },
                                                                                      { 206, 0x46700001 },
                                                                                      { 151, 0x44B80001 },
                                                                                      { 150, 0x44B00001 },
                                                                                      { 152, 0x44C00001 },
                                                                                      { 145, 0x44880001 } } };
    for (const auto& [zoneId, expectedActorId] : identities)
    {
        CAPTURE(zoneId);
        CHECK(bahamut::map::MakeAreaMasterActorId(zoneId) == expectedActorId);
        bahamut::map::ZoneDefinition zone;
        zone.id        = zoneId;
        zone.zoneName  = "testZone";
        zone.classPath = "/Area/Zone/ZoneMaster";
        bahamut::map::ZonePrivateArea privateArea;
        privateArea.classPath       = "/Area/PrivateArea/PrivateAreaMasterPast";
        privateArea.privateAreaName = "PrivateAreaMasterPast";
        const std::array plans      = {
            bahamut::map::BuildAreaMasterSpawnPlan(zone),
            bahamut::map::BuildAreaMasterSpawnPlan(zone, privateArea)
        };
        for (const auto& plan : plans)
        {
            REQUIRE(plan.Succeeded());
            REQUIRE(plan.entries.size() == 7);
            for (const auto& entry : plan.entries)
            {
                REQUIRE(entry.packet.has_value());
                CHECK(entry.packet->header.sourceId == expectedActorId);
                if (entry.kind == bahamut::map::SystemActorSpawnEntryKind::SetActorPositionPacket)
                {
                    bahamut::protocol::ByteReader reader(entry.packet->payload);
                    REQUIRE(reader.ReadUInt32().has_value());
                    CHECK(reader.ReadUInt32() == expectedActorId);
                }
            }
        }
    }

    // La Noscea is derived from the captured encoding, rather than a retail 128 witness.
    CHECK(bahamut::map::MakeAreaMasterActorId(128) == 0x44000001);
}
