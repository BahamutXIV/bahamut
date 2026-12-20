#include "actor_event_conditions.h"

#include "protocol/game/s2c/0x012e_set_talk_event_condition.h"
#include "protocol/game/s2c/0x0136_set_event_status.h"
#include "protocol/game/s2c/0x016b_set_notice_event_condition.h"
#include "protocol/game/s2c/0x016c_set_emote_event_condition.h"
#include "protocol/game/s2c/0x016f_set_push_event_condition_with_circle.h"
#include "protocol/game/s2c/0x0170_set_push_event_condition_with_fan.h"
#include "protocol/game/s2c/0x0175_set_push_event_condition_with_trigger_box.h"

#include <optional>
#include <string>
#include <utility>

namespace bahamut::map
{
namespace
{

[[nodiscard]] bool addPacketEntry(
    ActorEventConditionPacketPlan&     plan,
    ActorEventConditionEntryKind       kind,
    std::string                        conditionName,
    std::uint8_t                       eventStatusType,
    std::optional<protocol::SubPacket> packet)
{
    if (!packet.has_value())
    {
        plan.entries.clear();
        plan.error = ActorEventConditionError::PacketBuildFailed;
        return false;
    }

    plan.entries.push_back(
        { kind,
          std::move(conditionName),
          eventStatusType,
          std::move(packet) });
    return true;
}

} // namespace

bool ActorEventConditionEntry::HasPacket() const
{
    return packet.has_value();
}

bool ActorEventConditionPacketPlan::Succeeded() const
{
    return error == ActorEventConditionError::None;
}

ActorEventConditionPacketPlan BuildActorEventConditionPacketPlan(
    std::uint32_t               actorId,
    const ActorEventConditions& conditions)
{
    ActorEventConditionPacketPlan plan;

    for (const TalkEventCondition& condition : conditions.talkEventConditions)
    {
        if (!addPacketEntry(
                plan,
                ActorEventConditionEntryKind::SetTalkEventConditionPacket,
                condition.conditionName,
                0,
                protocol::map::BuildSetTalkEventConditionPacket(
                    actorId,
                    condition.conditionName,
                    condition.priority,
                    condition.nonBlocking)))
        {
            return plan;
        }
    }

    for (const NoticeEventCondition& condition : conditions.noticeEventConditions)
    {
        if (!addPacketEntry(
                plan,
                ActorEventConditionEntryKind::SetNoticeEventConditionPacket,
                condition.conditionName,
                0,
                protocol::map::BuildSetNoticeEventConditionPacket(
                    actorId,
                    condition.conditionName,
                    condition.unknown1,
                    condition.unknown2)))
        {
            return plan;
        }
    }

    for (const EmoteEventCondition& condition : conditions.emoteEventConditions)
    {
        if (!addPacketEntry(
                plan,
                ActorEventConditionEntryKind::SetEmoteEventConditionPacket,
                condition.conditionName,
                0,
                protocol::map::BuildSetEmoteEventConditionPacket(
                    actorId,
                    condition.conditionName,
                    condition.emoteId,
                    condition.unknown1,
                    condition.unknown2)))
        {
            return plan;
        }
    }

    for (const PushCircleEventCondition& condition : conditions.pushWithCircleEventConditions)
    {
        if (!addPacketEntry(
                plan,
                ActorEventConditionEntryKind::SetPushEventConditionWithCirclePacket,
                condition.conditionName,
                0,
                protocol::map::BuildSetPushEventConditionWithCirclePacket(
                    actorId,
                    condition.conditionName,
                    condition.radius,
                    condition.height.value_or(condition.radius), // CALIBRATION
                    condition.outwards,
                    condition.silent)))
        {
            return plan;
        }
    }

    for (const PushFanEventCondition& condition : conditions.pushWithFanEventConditions)
    {
        if (!addPacketEntry(
                plan,
                ActorEventConditionEntryKind::SetPushEventConditionWithFanPacket,
                condition.conditionName,
                0,
                protocol::map::BuildSetPushEventConditionWithFanPacket(
                    actorId,
                    condition.conditionName,
                    condition.radius,
                    condition.height.value_or(protocol::map::kPushFanDefaultHeight),
                    condition.outwards,
                    condition.silent)))
        {
            return plan;
        }
    }

    for (const PushBoxEventCondition& condition : conditions.pushWithBoxEventConditions)
    {
        if (!addPacketEntry(
                plan,
                ActorEventConditionEntryKind::SetPushEventConditionWithTriggerBoxPacket,
                condition.conditionName,
                0,
                protocol::map::BuildSetPushEventConditionWithTriggerBoxPacket(
                    actorId,
                    condition.conditionName,
                    condition.bgObj,
                    condition.layout,
                    condition.outwards,
                    condition.silent,
                    condition.reactName)))
        {
            return plan;
        }
    }

    return plan;
}

ActorEventConditionPacketPlan BuildActorEventStatusPacketPlan(
    std::uint32_t                     actorId,
    const ActorEventConditions&       conditions,
    const ActorEventConditionEnables& enables)
{
    ActorEventConditionPacketPlan plan;

    for (const TalkEventCondition& condition : conditions.talkEventConditions)
    {
        if (!addPacketEntry(
                plan,
                ActorEventConditionEntryKind::SetEventStatusPacket,
                condition.conditionName,
                protocol::map::kSetEventStatusTalk,
                protocol::map::BuildSetEventStatusPacket(
                    actorId,
                    enables.talk,
                    protocol::map::kSetEventStatusTalk,
                    condition.conditionName)))
        {
            return plan;
        }
    }

    for (const NoticeEventCondition& condition : conditions.noticeEventConditions)
    {
        if (!addPacketEntry(
                plan,
                ActorEventConditionEntryKind::SetEventStatusPacket,
                condition.conditionName,
                protocol::map::kSetEventStatusNotice,
                protocol::map::BuildSetEventStatusPacket(
                    actorId,
                    enables.notice,
                    protocol::map::kSetEventStatusNotice,
                    condition.conditionName)))
        {
            return plan;
        }
    }

    for (const EmoteEventCondition& condition : conditions.emoteEventConditions)
    {
        if (!addPacketEntry(
                plan,
                ActorEventConditionEntryKind::SetEventStatusPacket,
                condition.conditionName,
                protocol::map::kSetEventStatusEmote,
                protocol::map::BuildSetEventStatusPacket(
                    actorId,
                    enables.emote,
                    protocol::map::kSetEventStatusEmote,
                    condition.conditionName)))
        {
            return plan;
        }
    }

    for (const PushCircleEventCondition& condition : conditions.pushWithCircleEventConditions)
    {
        if (!addPacketEntry(
                plan,
                ActorEventConditionEntryKind::SetEventStatusPacket,
                condition.conditionName,
                protocol::map::kSetEventStatusPush,
                protocol::map::BuildSetEventStatusPacket(
                    actorId,
                    enables.push && condition.isEnabled,
                    protocol::map::kSetEventStatusPush,
                    condition.conditionName)))
        {
            return plan;
        }
    }

    for (const PushFanEventCondition& condition : conditions.pushWithFanEventConditions)
    {
        if (!addPacketEntry(
                plan,
                ActorEventConditionEntryKind::SetEventStatusPacket,
                condition.conditionName,
                protocol::map::kSetEventStatusPush,
                protocol::map::BuildSetEventStatusPacket(
                    actorId,
                    enables.push && condition.isEnabled,
                    protocol::map::kSetEventStatusPush,
                    condition.conditionName)))
        {
            return plan;
        }
    }

    for (const PushBoxEventCondition& condition : conditions.pushWithBoxEventConditions)
    {
        if (!addPacketEntry(
                plan,
                ActorEventConditionEntryKind::SetEventStatusPacket,
                condition.conditionName,
                protocol::map::kSetEventStatusPush,
                protocol::map::BuildSetEventStatusPacket(
                    actorId,
                    enables.push && condition.isEnabled,
                    protocol::map::kSetEventStatusPush,
                    condition.conditionName)))
        {
            return plan;
        }
    }

    return plan;
}

ActorEventConditionPacketPlan BuildActorEventStatusPacketPlan(
    std::uint32_t               actorId,
    const ActorEventConditions& conditions,
    bool                        enabled)
{
    return BuildActorEventStatusPacketPlan(
        actorId,
        conditions,
        ActorEventConditionEnables{ enabled, enabled, enabled, enabled });
}

} // namespace bahamut::map
