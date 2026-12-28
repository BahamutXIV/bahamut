#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "actor/actor_event_conditions.h"
#include "actor/actor_event_conditions_json.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"

namespace
{

std::optional<std::uint32_t> ReadUInt32At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadUInt32();
}

std::optional<float> ReadFloat32At(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(packet.payload).subspan(offset));
    return reader.ReadFloat32();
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

// The event_conditions JSON sql/actor_class.sql seeds for one class, or empty.
std::string SeededEventConditions(std::uint32_t actorClassId)
{
    std::ifstream     input(std::filesystem::current_path() / "sql" / "actor_class.sql");
    const std::string rowPrefix = "INSERT INTO actor_class VALUES (" + std::to_string(actorClassId) + ",";
    std::string       line;
    std::string       sets;
    while (std::getline(input, line))
    {
        if (line.starts_with("SET @"))
        {
            sets += line + '\n';
            continue;
        }
        if (!line.starts_with(rowPrefix))
        {
            continue;
        }
        const std::size_t variable = line.rfind('@');
        const std::size_t close    = line.rfind(");");
        if (variable == std::string::npos || close == std::string::npos || close < variable)
        {
            return {};
        }
        const std::string assignment = "SET " + line.substr(variable, close - variable) + " = '";
        const std::size_t start      = sets.find(assignment);
        if (start == std::string::npos)
        {
            return {};
        }
        const std::size_t begin = start + assignment.size();
        const std::size_t end   = sets.find("';", begin);
        return end == std::string::npos ? std::string{} : sets.substr(begin, end - begin);
    }
    return {};
}

bahamut::map::ActorEventConditions MakeEventConditions()
{
    bahamut::map::ActorEventConditions conditions;
    conditions.talkEventConditions.push_back({ 4, 0, "talkEvent" });
    conditions.noticeEventConditions.push_back({ 0x0E, 0x01, "noticeEvent" });
    conditions.emoteEventConditions.push_back({ 4, 0, 0x82, "emoteEvent" });
    conditions.pushWithCircleEventConditions.push_back({ "pushCircle", 2.5F, true, true });
    conditions.pushWithFanEventConditions.push_back({ "pushFan", 3.5F, false, false });
    conditions.pushWithBoxEventConditions.push_back({ 0x700, 0x800, "pushBox", "rx", true, true });
    return conditions;
}

TEST_CASE("Actor event condition plan keeps order", "[map][actor-event-conditions]")
{
    bahamut::map::ActorEventConditions          conditions = MakeEventConditions();
    bahamut::map::ActorEventConditionPacketPlan plan =
        bahamut::map::BuildActorEventConditionPacketPlan(0x100, conditions);

    BAHAMUT_REQUIRE(plan.Succeeded(), "actor event condition plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 6, "actor event condition plan should emit all condition packets");

    BAHAMUT_REQUIRE(plan.entries[0].kind == bahamut::map::ActorEventConditionEntryKind::SetTalkEventConditionPacket, "actor event condition plan should send talk first");
    BAHAMUT_REQUIRE(plan.entries[1].kind == bahamut::map::ActorEventConditionEntryKind::SetNoticeEventConditionPacket, "actor event condition plan should send notice second");
    BAHAMUT_REQUIRE(plan.entries[2].kind == bahamut::map::ActorEventConditionEntryKind::SetEmoteEventConditionPacket, "actor event condition plan should send emote third");
    BAHAMUT_REQUIRE(plan.entries[3].kind == bahamut::map::ActorEventConditionEntryKind::SetPushEventConditionWithCirclePacket, "actor event condition plan should send push circle fourth");
    BAHAMUT_REQUIRE(plan.entries[4].kind == bahamut::map::ActorEventConditionEntryKind::SetPushEventConditionWithFanPacket, "actor event condition plan should send push fan fifth");
    BAHAMUT_REQUIRE(plan.entries[5].kind == bahamut::map::ActorEventConditionEntryKind::SetPushEventConditionWithTriggerBoxPacket, "actor event condition plan should send push box last");
    BAHAMUT_REQUIRE((plan.entries[0].HasPacket() && HasOpcode(*plan.entries[0].packet, bahamut::protocol::MapServerOpcode::SetTalkEventCondition)), "actor event condition plan should build talk packet");
    BAHAMUT_REQUIRE((plan.entries[1].HasPacket() && HasOpcode(*plan.entries[1].packet, bahamut::protocol::MapServerOpcode::SetNoticeEventCondition)), "actor event condition plan should build notice packet");
    BAHAMUT_REQUIRE((plan.entries[2].HasPacket() && HasOpcode(*plan.entries[2].packet, bahamut::protocol::MapServerOpcode::SetEmoteEventCondition)), "actor event condition plan should build emote packet");
    BAHAMUT_REQUIRE((plan.entries[3].HasPacket() && HasOpcode(*plan.entries[3].packet, bahamut::protocol::MapServerOpcode::SetPushEventConditionWithCircle)), "actor event condition plan should build push circle packet");
    BAHAMUT_REQUIRE((plan.entries[4].HasPacket() && HasOpcode(*plan.entries[4].packet, bahamut::protocol::MapServerOpcode::SetPushEventConditionWithFan)), "actor event condition plan should build push fan packet");
    BAHAMUT_REQUIRE((plan.entries[5].HasPacket() && HasOpcode(*plan.entries[5].packet, bahamut::protocol::MapServerOpcode::SetPushEventConditionWithTriggerBox)), "actor event condition plan should build push box packet");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[0].packet, 2, "talkEvent"), "actor event condition plan should preserve talk condition name");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[1].packet, 2, "noticeEvent"), "actor event condition plan should preserve notice condition name");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[2].packet, 4, "emoteEvent"), "actor event condition plan should preserve emote condition name");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[3].packet, 0x13, "pushCircle"), "actor event condition plan should preserve push circle condition name");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[4].packet, 0x1B, "pushFan"), "actor event condition plan should preserve push fan condition name");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[5].packet, 0x17, "pushBox"), "actor event condition plan should preserve push box condition name");
}

TEST_CASE("Seeded aetheryte and mining point circles reach the wire", "[map][actor-event-conditions]")
{
    struct Expected
    {
        std::uint32_t actorClassId;
        float         radius;
        float         height;
    };

    for (const Expected& expected : { Expected{ 1280061, 10.0F, 10.0F }, Expected{ 1200052, 3.0F, 30.0F }, Expected{ 1280067, 3.0F, 10.0F } })
    {
        CAPTURE(expected.actorClassId);
        const auto parsed = bahamut::map::ParseActorEventConditions(SeededEventConditions(expected.actorClassId));
        REQUIRE(parsed.has_value());
        const auto plan = bahamut::map::BuildActorEventConditionPacketPlan(0x100, *parsed);
        REQUIRE(plan.Succeeded());

        int circles = 0;
        for (const auto& entry : plan.entries)
        {
            if (entry.kind != bahamut::map::ActorEventConditionEntryKind::SetPushEventConditionWithCirclePacket)
            {
                continue;
            }
            REQUIRE(entry.HasPacket());
            ++circles;
            CHECK(ReadFloat32At(*entry.packet, 0).value_or(0.0F) == expected.radius);
            CHECK(ReadFloat32At(*entry.packet, 8).value_or(0.0F) == expected.height);
        }
        CHECK(circles == 2);
    }
}

TEST_CASE("Actor event status plan keeps order and types", "[map][actor-event-conditions]")
{
    bahamut::map::ActorEventConditions          conditions = MakeEventConditions();
    bahamut::map::ActorEventConditionPacketPlan plan =
        bahamut::map::BuildActorEventStatusPacketPlan(0x100, conditions);

    BAHAMUT_REQUIRE(plan.Succeeded(), "actor event status plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 6, "actor event status plan should emit all status packets");

    for (const bahamut::map::ActorEventConditionEntry& entry : plan.entries)
    {
        BAHAMUT_REQUIRE(entry.kind == bahamut::map::ActorEventConditionEntryKind::SetEventStatusPacket, "actor event status plan entries should all be status packets");
        BAHAMUT_REQUIRE(entry.HasPacket(), "actor event status plan entries should carry packets");
        BAHAMUT_REQUIRE(HasOpcode(*entry.packet, bahamut::protocol::MapServerOpcode::SetEventStatus), "actor event status plan should build SetEventStatus packets");
    }

    std::optional<std::uint32_t> enabled = ReadUInt32At(*plan.entries[0].packet, 0);

    BAHAMUT_REQUIRE((enabled.has_value() && *enabled == 1), "actor event status plan should enable status by default");
    BAHAMUT_REQUIRE((plan.entries[0].eventStatusType == 1 && plan.entries[0].packet->payload[4] == 1), "actor event status plan should use talk status type");
    BAHAMUT_REQUIRE((plan.entries[1].eventStatusType == 5 && plan.entries[1].packet->payload[4] == 5), "actor event status plan should use notice status type");
    BAHAMUT_REQUIRE((plan.entries[2].eventStatusType == 3 && plan.entries[2].packet->payload[4] == 3), "actor event status plan should use emote status type");
    BAHAMUT_REQUIRE((plan.entries[3].eventStatusType == 2 && plan.entries[3].packet->payload[4] == 2), "actor event status plan should use push circle status type");
    BAHAMUT_REQUIRE((plan.entries[4].eventStatusType == 2 && plan.entries[4].packet->payload[4] == 2), "actor event status plan should use push fan status type");
    BAHAMUT_REQUIRE((plan.entries[5].eventStatusType == 2 && plan.entries[5].packet->payload[4] == 2), "actor event status plan should use push box status type");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[0].packet, 5, "talkEvent"), "actor event status plan should preserve talk condition name");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[1].packet, 5, "noticeEvent"), "actor event status plan should preserve notice condition name");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[2].packet, 5, "emoteEvent"), "actor event status plan should preserve emote condition name");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[3].packet, 5, "pushCircle"), "actor event status plan should preserve push circle condition name");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[4].packet, 5, "pushFan"), "actor event status plan should preserve push fan condition name");
    BAHAMUT_REQUIRE(PayloadMatchesString(*plan.entries[5].packet, 5, "pushBox"), "actor event status plan should preserve push box condition name");
}

TEST_CASE("Actor event status plan can disable", "[map][actor-event-conditions]")
{
    bahamut::map::ActorEventConditions conditions;
    conditions.talkEventConditions.push_back({ 4, 0, "talkEvent" });
    bahamut::map::ActorEventConditionPacketPlan plan =
        bahamut::map::BuildActorEventStatusPacketPlan(0x100, conditions, false);

    std::optional<std::uint32_t> enabled = plan.entries.empty()
                                               ? std::nullopt
                                               : ReadUInt32At(*plan.entries[0].packet, 0);

    BAHAMUT_REQUIRE(plan.Succeeded(), "disabled actor event status plan should succeed");
    BAHAMUT_REQUIRE(plan.entries.size() == 1, "disabled actor event status plan should emit one packet");
    BAHAMUT_REQUIRE((enabled.has_value() && *enabled == 0), "disabled actor event status plan should write disabled flag");
}

TEST_CASE("Push isEnabled gates status but not condition", "[map][actor-event-conditions]")
{
    bahamut::map::ActorEventConditions conditions;
    conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 10.0F, false, false, false });

    bahamut::map::ActorEventConditionPacketPlan conditionPlan =
        bahamut::map::BuildActorEventConditionPacketPlan(0x100, conditions);
    bahamut::map::ActorEventConditionPacketPlan statusPlan =
        bahamut::map::BuildActorEventStatusPacketPlan(0x100, conditions);

    // The quest overlay arms the trigger from the registry copy, where
    // isEnabled stays true.
    bahamut::map::ActorEventConditions armed;
    armed.pushWithCircleEventConditions.push_back({ "pushDefault", 10.0F, false, false });
    bahamut::map::ActorEventConditionPacketPlan armedPlan =
        bahamut::map::BuildActorEventStatusPacketPlan(
            0x100,
            armed,
            bahamut::map::ActorEventConditionEnables{ true, true, true, true });

    std::optional<std::uint32_t> disarmedFlag = statusPlan.entries.empty()
                                                    ? std::nullopt
                                                    : ReadUInt32At(*statusPlan.entries[0].packet, 0);
    std::optional<std::uint32_t> armedFlag    = armedPlan.entries.empty()
                                                    ? std::nullopt
                                                    : ReadUInt32At(*armedPlan.entries[0].packet, 0);

    BAHAMUT_REQUIRE((conditionPlan.Succeeded() && conditionPlan.entries.size() == 1), "a disarmed push circle should still define its condition");
    BAHAMUT_REQUIRE((statusPlan.Succeeded() && statusPlan.entries.size() == 1), "a disarmed push circle should still emit an event status packet");
    BAHAMUT_REQUIRE((disarmedFlag.has_value() && *disarmedFlag == 0), "isEnabled false should stream the push status disabled");
    BAHAMUT_REQUIRE((armedFlag.has_value() && *armedFlag == 1), "the quest overlay should still arm a push circle whose isEnabled is true");
}

TEST_CASE("Push conditions resolve height and block type on the wire", "[map][actor-event-conditions]")
{
    bahamut::map::ActorEventConditions conditions;
    conditions.pushWithCircleEventConditions.push_back({ "blocking", 6.0F, false, false });
    conditions.pushWithCircleEventConditions.push_back({ "nonBlock", 50.0F, false, true, true, 30.0F });
    conditions.pushWithFanEventConditions.push_back({ "door", 4.0F, false, true });
    conditions.pushWithFanEventConditions.push_back({ "tallDoor", 4.0F, false, true, true, 5.0F });

    bahamut::map::ActorEventConditionPacketPlan plan =
        bahamut::map::BuildActorEventConditionPacketPlan(0x100, conditions);
    BAHAMUT_REQUIRE((plan.Succeeded() && plan.entries.size() == 4), "push condition plan should emit every condition");

    const bahamut::protocol::SubPacket& blocking = *plan.entries[0].packet;
    const bahamut::protocol::SubPacket& nonBlock = *plan.entries[1].packet;
    BAHAMUT_REQUIRE(ReadFloat32At(blocking, 0x08) == 6.0F, "a circle's height should default to its radius");
    BAHAMUT_REQUIRE((blocking.payload[0x11] == 3 && blocking.payload[0x12] == 0), "a blocking circle should carry block type 3");
    BAHAMUT_REQUIRE(ReadFloat32At(nonBlock, 0x08) == 30.0F, "a circle height override should reach the wire");
    BAHAMUT_REQUIRE((nonBlock.payload[0x11] == 0 && nonBlock.payload[0x12] == 1), "a non-blocking circle should carry no block type");
    BAHAMUT_REQUIRE(ReadFloat32At(*plan.entries[2].packet, 0x10) == 2.0F, "a fan's height should default to 2");
    BAHAMUT_REQUIRE(ReadFloat32At(*plan.entries[3].packet, 0x10) == 5.0F, "a fan height override should reach the wire");
}

TEST_CASE("Empty actor event condition plans succeed", "[map][actor-event-conditions]")
{
    bahamut::map::ActorEventConditions          conditions;
    bahamut::map::ActorEventConditionPacketPlan conditionsPlan =
        bahamut::map::BuildActorEventConditionPacketPlan(0x100, conditions);
    bahamut::map::ActorEventConditionPacketPlan statusPlan =
        bahamut::map::BuildActorEventStatusPacketPlan(0x100, conditions);

    BAHAMUT_REQUIRE(conditionsPlan.Succeeded(), "empty actor condition plan should succeed");
    BAHAMUT_REQUIRE(conditionsPlan.entries.empty(), "empty actor condition plan should emit no packets");
    BAHAMUT_REQUIRE(statusPlan.Succeeded(), "empty actor status plan should succeed");
    BAHAMUT_REQUIRE(statusPlan.entries.empty(), "empty actor status plan should emit no packets");
}

} // namespace
