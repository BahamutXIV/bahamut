#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::map
{

enum class ActorEventConditionError
{
    None,
    PacketBuildFailed
};

enum class ActorEventConditionEntryKind
{
    SetTalkEventConditionPacket,
    SetNoticeEventConditionPacket,
    SetEmoteEventConditionPacket,
    SetPushEventConditionWithCirclePacket,
    SetPushEventConditionWithFanPacket,
    SetPushEventConditionWithTriggerBoxPacket,
    SetEventStatusPacket
};

struct TalkEventCondition
{
    std::uint8_t priority    = 4;
    std::uint8_t nonBlocking = 0;
    std::string  conditionName;
};

struct NoticeEventCondition
{
    std::uint8_t unknown1 = 0;
    std::uint8_t unknown2 = 0;
    std::string  conditionName;
};

struct EmoteEventCondition
{
    std::uint8_t  unknown1 = 4;
    std::uint8_t  unknown2 = 0;
    std::uint16_t emoteId  = 0;
    std::string   conditionName;
};

// isEnabled false ships the trigger disarmed: the condition is still defined so
// a quest can arm it later, but its event status streams disabled. An unset
// height is the radius for a circle and kPushFanDefaultHeight for a fan.
struct PushCircleEventCondition
{
    std::string          conditionName;
    float                radius    = 30.0F;
    bool                 outwards  = false;
    bool                 silent    = true;
    bool                 isEnabled = true;
    std::optional<float> height    = std::nullopt;
};

struct PushFanEventCondition
{
    std::string          conditionName;
    float                radius    = 30.0F;
    bool                 outwards  = false;
    bool                 silent    = true;
    bool                 isEnabled = true;
    std::optional<float> height    = std::nullopt;
};

struct PushBoxEventCondition
{
    std::uint32_t bgObj  = 0;
    std::uint32_t layout = 0;
    std::string   conditionName;
    std::string   reactName;
    bool          outwards  = false;
    bool          silent    = true;
    bool          isEnabled = true;
};

struct ActorEventConditions
{
    std::vector<TalkEventCondition>       talkEventConditions;
    std::vector<NoticeEventCondition>     noticeEventConditions;
    std::vector<EmoteEventCondition>      emoteEventConditions;
    std::vector<PushCircleEventCondition> pushWithCircleEventConditions;
    std::vector<PushFanEventCondition>    pushWithFanEventConditions;
    std::vector<PushBoxEventCondition>    pushWithBoxEventConditions;
};

struct ActorEventConditionEntry
{
    ActorEventConditionEntryKind       kind = ActorEventConditionEntryKind::SetTalkEventConditionPacket;
    std::string                        conditionName;
    std::uint8_t                       eventStatusType = 0;
    std::optional<protocol::SubPacket> packet;

    [[nodiscard]] bool HasPacket() const;
};

struct ActorEventConditionPacketPlan
{
    ActorEventConditionError              error = ActorEventConditionError::None;
    std::vector<ActorEventConditionEntry> entries;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ActorEventConditionPacketPlan BuildActorEventConditionPacketPlan(
    std::uint32_t               actorId,
    const ActorEventConditions& conditions);

struct ActorEventConditionEnables
{
    bool talk   = true;
    bool notice = true;
    bool emote  = true;
    bool push   = true;
};

// Each condition type can be enabled independently; a push condition also has
// to carry isEnabled to stream enabled.
[[nodiscard]] ActorEventConditionPacketPlan BuildActorEventStatusPacketPlan(
    std::uint32_t                     actorId,
    const ActorEventConditions&       conditions,
    const ActorEventConditionEnables& enables);

[[nodiscard]] ActorEventConditionPacketPlan BuildActorEventStatusPacketPlan(
    std::uint32_t               actorId,
    const ActorEventConditions& conditions,
    bool                        enabled = true);

} // namespace bahamut::map
