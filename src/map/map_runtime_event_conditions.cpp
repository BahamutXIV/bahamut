#include "map_runtime.h"
#include "map_runtime_internal.h"

#include "actor/actor_event_conditions.h"
#include "protocol/game/s2c/0x012e_set_talk_event_condition.h"
#include "protocol/game/s2c/0x0136_set_event_status.h"
#include "protocol/game/s2c/0x016b_set_notice_event_condition.h"
#include "protocol/game/s2c/0x016c_set_emote_event_condition.h"
#include "protocol/game/s2c/0x016f_set_push_event_condition_with_circle.h"
#include "protocol/game/s2c/0x0170_set_push_event_condition_with_fan.h"
#include "protocol/game/s2c/0x0175_set_push_event_condition_with_trigger_box.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace bahamut::map
{
namespace
{

[[nodiscard]] MapContentActorState* findContentActorByActorId(
    MapSession&   session,
    std::uint32_t actorId)
{
    for (MapContentAreaState& area : session.contentAreas)
    {
        for (MapContentActorState& actor : area.spawnedActors)
        {
            if (actor.actorId == actorId)
            {
                return &actor;
            }
        }
    }
    return nullptr;
}

void recordContentActorEventCondition(
    MapSession&      session,
    std::uint32_t    actorId,
    std::string_view conditionName,
    bool             enabled,
    std::uint8_t     type)
{
    MapContentActorState* actor = findContentActorByActorId(session, actorId);
    if (actor == nullptr)
    {
        return;
    }
    if (!actor->eventConditions.has_value())
    {
        actor->eventConditions.emplace();
    }
    ActorEventConditions& conditions = *actor->eventConditions;
    const std::string     name(conditionName);

    const auto eraseByName = [&name](auto& vec)
    {
        vec.erase(
            std::remove_if(
                vec.begin(),
                vec.end(),
                [&name](const auto& condition)
                {
                    return condition.conditionName == name;
                }),
            vec.end());
    };

    switch (type)
    {
        case protocol::map::kSetEventStatusPush:
            eraseByName(conditions.pushWithCircleEventConditions);
            if (enabled)
            {
                PushCircleEventCondition condition;
                condition.conditionName = name;
                conditions.pushWithCircleEventConditions.push_back(std::move(condition));
            }
            break;
        case protocol::map::kSetEventStatusTalk:
            eraseByName(conditions.talkEventConditions);
            if (enabled)
            {
                TalkEventCondition condition;
                condition.conditionName = name;
                conditions.talkEventConditions.push_back(std::move(condition));
            }
            break;
        case protocol::map::kSetEventStatusEmote:
            eraseByName(conditions.emoteEventConditions);
            if (enabled)
            {
                EmoteEventCondition condition;
                condition.conditionName = name;
                conditions.emoteEventConditions.push_back(std::move(condition));
            }
            break;
        case protocol::map::kSetEventStatusNotice:
            eraseByName(conditions.noticeEventConditions);
            if (enabled)
            {
                NoticeEventCondition condition;
                condition.conditionName = name;
                conditions.noticeEventConditions.push_back(std::move(condition));
            }
            break;
        default:
            break;
    }
}

} // namespace

EventRuntimeResult MapRuntime::SetEventStatus(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::string_view conditionName,
    bool             enabled,
    std::uint8_t     type)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetEventStatusPacket(actorId, enabled, type, conditionName);
    if (!runtime_detail::AppendEventPacket(result, std::move(packet)))
    {
        return result;
    }
    recordContentActorEventCondition(*session, actorId, conditionName, enabled, type);
    return result;
}

EventRuntimeResult MapRuntime::SetTalkEventCondition(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::string_view conditionName,
    bool             nonBlocking)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetTalkEventConditionPacket(
            actorId,
            conditionName,
            nonBlocking);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetNoticeEventCondition(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::string_view conditionName,
    std::uint8_t     unknown1,
    std::uint8_t     unknown2)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetNoticeEventConditionPacket(
            actorId,
            conditionName,
            unknown1,
            unknown2);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetEmoteEventCondition(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::string_view conditionName,
    std::uint16_t    emoteId,
    std::uint8_t     unknown1,
    std::uint8_t     unknown2)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetEmoteEventConditionPacket(
            actorId,
            conditionName,
            emoteId,
            unknown1,
            unknown2);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetPushEventConditionWithCircle(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::string_view conditionName,
    float            radius,
    bool             outwards,
    bool             silent)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetPushEventConditionWithCirclePacket(
            actorId,
            conditionName,
            radius,
            radius,
            outwards,
            silent);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetPushEventConditionWithFan(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::string_view conditionName,
    float            radius,
    bool             outwards,
    bool             silent)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetPushEventConditionWithFanPacket(
            actorId,
            conditionName,
            radius,
            protocol::map::kPushFanDefaultHeight,
            outwards,
            silent);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetPushEventConditionWithTriggerBox(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::string_view conditionName,
    std::uint32_t    bgObj,
    std::uint32_t    layout,
    bool             outwards,
    bool             silent,
    std::string_view reactName)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetPushEventConditionWithTriggerBoxPacket(
            actorId,
            conditionName,
            bgObj,
            layout,
            outwards,
            silent,
            reactName);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

} // namespace bahamut::map
