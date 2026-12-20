#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string_view>

#include "actor/quest_apply.h"
#include "actor/quest_broadcast.h"
#include "actor/quest_state.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "protocol/game/s2c/0x00e3_set_actor_quest_graphic.h"
#include "protocol/opcodes.h"

namespace
{

std::size_t CountOpcode(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    bahamut::protocol::MapServerOpcode               opcode)
{
    std::size_t count = 0;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        if (HasOpcode(packet, opcode))
        {
            ++count;
        }
    }
    return count;
}

bahamut::map::ActorEventConditions MakeConditions()
{
    bahamut::map::ActorEventConditions conditions;
    conditions.talkEventConditions.push_back({ 4, 0, "talkDefault" });
    conditions.noticeEventConditions.push_back({ 0, 0, "noticeEvent" });
    conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true });
    return conditions;
}

// The last status for a condition is the one the client keeps.
std::optional<bool> EventStatusEnabledFor(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    std::string_view                                 conditionName)
{
    std::optional<bool> enabled;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetEventStatus) ||
            packet.payload.size() < 5 + conditionName.size())
        {
            continue;
        }
        const std::string_view name(
            reinterpret_cast<const char*>(packet.payload.data()) + 5,
            conditionName.size());
        if (name == conditionName)
        {
            enabled = packet.payload[0] != 0;
        }
    }
    return enabled;
}

std::optional<std::uint32_t> QuestGraphicIcon(const std::vector<bahamut::protocol::SubPacket>& packets)
{
    std::optional<std::uint32_t> icon;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) && packet.payload.size() >= 4)
        {
            icon = static_cast<std::uint32_t>(packet.payload[0]) | (static_cast<std::uint32_t>(packet.payload[1]) << 8) | (static_cast<std::uint32_t>(packet.payload[2]) << 16) | (static_cast<std::uint32_t>(packet.payload[3]) << 24);
        }
    }
    return icon;
}

TEST_CASE("Quest update broadcast builds status and graphic", "[map][quest-broadcast]")
{
    bahamut::map::ActorEventConditions conditions = MakeConditions();
    bahamut::map::QuestEnpcBroadcast   broadcast  = bahamut::map::BuildQuestEnpcUpdateBroadcast(
        0x45300001,
        conditions,
        bahamut::map::QuestFlagGraphic::Plate,
        bahamut::map::ActorEventConditionEnables{});

    BAHAMUT_REQUIRE(broadcast.Succeeded(), "update broadcast should succeed");
    BAHAMUT_REQUIRE(broadcast.packets.size() == 4, "update broadcast should emit one status per condition plus the quest graphic");
    BAHAMUT_REQUIRE(CountOpcode(broadcast.packets, bahamut::protocol::MapServerOpcode::SetEventStatus) == 3, "update broadcast should emit three SetEventStatus packets");
    BAHAMUT_REQUIRE(CountOpcode(broadcast.packets, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) == 1, "update broadcast should emit one SetActorQuestGraphic packet");
}

TEST_CASE("Quest clear broadcast builds the default status and none graphic", "[map][quest-broadcast]")
{
    bahamut::map::ActorEventConditions conditions = MakeConditions();
    bahamut::map::QuestEnpcBroadcast   broadcast  = bahamut::map::BuildQuestEnpcClearBroadcast(
        0x45300002,
        conditions);

    BAHAMUT_REQUIRE(broadcast.Succeeded(), "clear broadcast should succeed");
    BAHAMUT_REQUIRE(broadcast.packets.size() == 4, "clear broadcast should emit one status per condition plus the quest graphic");
    BAHAMUT_REQUIRE(CountOpcode(broadcast.packets, bahamut::protocol::MapServerOpcode::SetEventStatus) == 3, "clear broadcast should emit three SetEventStatus packets");
    BAHAMUT_REQUIRE(CountOpcode(broadcast.packets, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) == 1, "clear broadcast should emit one SetActorQuestGraphic packet");
}

TEST_CASE("Quest clear broadcast restores the talk default enabled", "[map][quest-broadcast]")
{
    bahamut::map::ActorEventConditions conditions = MakeConditions();
    bahamut::map::QuestEnpcBroadcast   broadcast  = bahamut::map::BuildQuestEnpcClearBroadcast(
        0x45300004,
        conditions);

    const std::optional<bool> talkEnabled = EventStatusEnabledFor(broadcast.packets, "talkDefault");
    BAHAMUT_REQUIRE(broadcast.Succeeded(), "clear broadcast should succeed");
    BAHAMUT_REQUIRE(talkEnabled.has_value(), "clear broadcast should restore the talkDefault condition");
    BAHAMUT_REQUIRE(*talkEnabled, "clear broadcast should re-enable talkDefault so the NPC stays talkable");
}

TEST_CASE("Quest clear broadcast keeps a disabled push condition disabled", "[map][quest-broadcast]")
{
    bahamut::map::ActorEventConditions conditions;
    conditions.pushWithCircleEventConditions.push_back({ "pushGated", 30.0F, false, true, false });
    bahamut::map::QuestEnpcBroadcast broadcast = bahamut::map::BuildQuestEnpcClearBroadcast(
        0x45300005,
        conditions);

    const std::optional<bool> pushEnabled = EventStatusEnabledFor(broadcast.packets, "pushGated");
    BAHAMUT_REQUIRE(broadcast.Succeeded(), "clear broadcast should succeed");
    BAHAMUT_REQUIRE(pushEnabled.has_value(), "clear broadcast should restore the pushGated condition");
    BAHAMUT_REQUIRE(!*pushEnabled, "clear broadcast must not arm a push condition whose isEnabled is false");
}

TEST_CASE("Quest clear broadcast disarms an armed push condition", "[map][quest-broadcast]")
{
    bahamut::map::ActorEventConditions conditions;
    conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 30.0F, false, true, true });
    bahamut::map::QuestEnpcBroadcast broadcast = bahamut::map::BuildQuestEnpcClearBroadcast(
        0x45300006,
        conditions);

    const std::optional<bool> pushEnabled = EventStatusEnabledFor(broadcast.packets, "pushDefault");
    BAHAMUT_REQUIRE(broadcast.Succeeded(), "clear broadcast should succeed");
    BAHAMUT_REQUIRE(pushEnabled.has_value(), "clear broadcast should address the pushDefault condition");
    BAHAMUT_REQUIRE(!*pushEnabled, "clear broadcast must disarm a push trigger the quest armed");
}

TEST_CASE("Quest clear broadcast restores a class armed push", "[map][quest-broadcast]")
{
    bahamut::map::ActorEventConditions conditions;
    conditions.pushWithCircleEventConditions.push_back({ "pushDefault", 3.0F, false, true, true });
    bahamut::map::QuestEnpcBroadcast broadcast = bahamut::map::BuildQuestEnpcClearBroadcast(
        0x45300008,
        conditions,
        /*pushEnabledByDefault=*/true);

    const std::optional<bool> pushEnabled = EventStatusEnabledFor(broadcast.packets, "pushDefault");
    BAHAMUT_REQUIRE(broadcast.Succeeded(), "clear broadcast should succeed");
    BAHAMUT_REQUIRE(pushEnabled.has_value(), "clear broadcast should address the pushDefault condition");
    BAHAMUT_REQUIRE(*pushEnabled, "clear broadcast must restore a push the actor class ships armed");
}

TEST_CASE("Quest clear broadcast emits the none graphic", "[map][quest-broadcast]")
{
    bahamut::map::ActorEventConditions conditions = MakeConditions();
    bahamut::map::QuestEnpcBroadcast   broadcast  = bahamut::map::BuildQuestEnpcClearBroadcast(
        0x45300007,
        conditions);

    const std::optional<std::uint32_t> icon = QuestGraphicIcon(broadcast.packets);
    BAHAMUT_REQUIRE(broadcast.Succeeded(), "clear broadcast should succeed");
    BAHAMUT_REQUIRE(icon.has_value(), "clear broadcast should emit a SetActorQuestGraphic packet");
    BAHAMUT_REQUIRE(*icon == static_cast<std::uint32_t>(bahamut::protocol::map::kSetActorQuestGraphicNone), "clear broadcast must send the NONE quest-marker graphic");
}

TEST_CASE("Quest graphic broadcast emits only the graphic", "[map][quest-broadcast]")
{
    bahamut::map::QuestEnpcBroadcast broadcast = bahamut::map::BuildQuestEnpcGraphicBroadcast(
        0x45300009,
        bahamut::map::QuestFlagGraphic::Map);

    BAHAMUT_REQUIRE(broadcast.Succeeded(), "graphic-only broadcast should succeed");
    BAHAMUT_REQUIRE(broadcast.packets.size() == 1, "graphic-only broadcast should emit exactly one packet");
    BAHAMUT_REQUIRE(CountOpcode(broadcast.packets, bahamut::protocol::MapServerOpcode::SetEventStatus) == 0, "graphic-only broadcast must not emit any SetEventStatus packet");
    BAHAMUT_REQUIRE(CountOpcode(broadcast.packets, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) == 1, "graphic-only broadcast should emit the SetActorQuestGraphic packet");
}

TEST_CASE("Quest update broadcast with empty conditions still emits the quest graphic", "[map][quest-broadcast]")
{
    bahamut::map::ActorEventConditions conditions;
    bahamut::map::QuestEnpcBroadcast   broadcast = bahamut::map::BuildQuestEnpcUpdateBroadcast(
        0x45300003,
        conditions,
        bahamut::map::QuestFlagGraphic::None,
        bahamut::map::ActorEventConditionEnables{});

    BAHAMUT_REQUIRE(broadcast.Succeeded(), "broadcast with empty conditions should still succeed");
    BAHAMUT_REQUIRE(broadcast.packets.size() == 1, "broadcast with empty conditions should still emit the quest graphic");
    BAHAMUT_REQUIRE(CountOpcode(broadcast.packets, bahamut::protocol::MapServerOpcode::SetActorQuestGraphic) == 1, "empty-conditions broadcast should emit only the SetActorQuestGraphic packet");
}

TEST_CASE("Applying a quest set enpc emits for a new enpc", "[map][quest-broadcast]")
{
    bahamut::map::Quest quest;
    quest.questId = 110001;
    bahamut::map::QuestEnpc enpc;
    enpc.actorClassId                                    = 9001;
    enpc.questFlagType                                   = 2;
    enpc.isSpawned                                       = true;
    enpc.isTalkEnabled                                   = true;
    bahamut::map::ActorEventConditions        conditions = MakeConditions();
    std::vector<bahamut::protocol::SubPacket> sink;

    bahamut::map::QuestApplyOutcome outcome = bahamut::map::ApplyQuestSetEnpc(
        quest,
        enpc,
        0x45300001,
        conditions,
        sink);

    BAHAMUT_REQUIRE(outcome.addOutcomeKind == bahamut::map::AddEnpcOutcomeKind::New, "first apply should report New outcome");
    BAHAMUT_REQUIRE(!outcome.packetBuildFailed, "apply should not report packet build failure");
    BAHAMUT_REQUIRE(outcome.packetsEmitted == 4, "apply should emit 3 status + 1 graphic = 4 packets");
    BAHAMUT_REQUIRE(sink.size() == 4, "sink should receive the broadcast packets");
    BAHAMUT_REQUIRE(quest.state.Dirty(), "apply should mark quest state dirty");
    BAHAMUT_REQUIRE(quest.state.HasEnpc(9001), "apply should record the enpc as current");
}

TEST_CASE("Applying a quest set enpc skips the broadcast for an unchanged enpc", "[map][quest-broadcast]")
{
    bahamut::map::Quest quest;
    quest.questId = 110001;
    bahamut::map::QuestEnpc enpc;
    enpc.actorClassId                                    = 9001;
    enpc.questFlagType                                   = 1;
    enpc.isTalkEnabled                                   = true;
    bahamut::map::ActorEventConditions        conditions = MakeConditions();
    std::vector<bahamut::protocol::SubPacket> sink;

    (void)bahamut::map::ApplyQuestSetEnpc(quest, enpc, 0x45300001, conditions, sink);
    quest.state.BeginSequenceSwap();
    sink.clear();
    quest.state.ClearDirty();

    bahamut::map::QuestApplyOutcome outcome = bahamut::map::ApplyQuestSetEnpc(
        quest,
        enpc,
        0x45300001,
        conditions,
        sink);

    BAHAMUT_REQUIRE(outcome.addOutcomeKind == bahamut::map::AddEnpcOutcomeKind::Unchanged, "recycled identical enpc should report Unchanged");
    BAHAMUT_REQUIRE(outcome.packetsEmitted == 0, "Unchanged outcome should skip broadcast");
    BAHAMUT_REQUIRE(sink.empty(), "sink should stay empty for Unchanged");
    BAHAMUT_REQUIRE(!quest.state.Dirty(), "Unchanged outcome should not mark the quest dirty");
}

TEST_CASE("Applying a quest set enpc emits for an updated enpc", "[map][quest-broadcast]")
{
    bahamut::map::Quest quest;
    quest.questId = 110001;
    bahamut::map::QuestEnpc original;
    original.actorClassId                                = 9001;
    original.questFlagType                               = 2;
    original.isTalkEnabled                               = true;
    bahamut::map::ActorEventConditions        conditions = MakeConditions();
    std::vector<bahamut::protocol::SubPacket> sink;

    (void)bahamut::map::ApplyQuestSetEnpc(quest, original, 0x45300001, conditions, sink);
    quest.state.BeginSequenceSwap();
    sink.clear();
    quest.state.ClearDirty();

    bahamut::map::QuestEnpc updated = original;
    updated.questFlagType           = 1;
    updated.isPushEnabled           = true;

    bahamut::map::QuestApplyOutcome outcome = bahamut::map::ApplyQuestSetEnpc(
        quest,
        updated,
        0x45300001,
        conditions,
        sink);

    BAHAMUT_REQUIRE(outcome.addOutcomeKind == bahamut::map::AddEnpcOutcomeKind::Updated, "mutated recycled enpc should report Updated");
    BAHAMUT_REQUIRE(outcome.packetsEmitted == 4, "Updated outcome should broadcast all packets");
    BAHAMUT_REQUIRE(quest.state.Dirty(), "Updated outcome should mark the quest dirty");
}

} // namespace
