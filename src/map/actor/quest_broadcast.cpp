#include "quest_broadcast.h"

#include "protocol/game/s2c/0x00e3_set_actor_quest_graphic.h"

#include <utility>

namespace bahamut::map
{
namespace
{

bool appendStatusPackets(
    std::vector<protocol::SubPacket>& packets,
    std::uint32_t                     actorId,
    const ActorEventConditions&       conditions,
    const ActorEventConditionEnables& enables)
{
    ActorEventConditionPacketPlan statusPlan =
        BuildActorEventStatusPacketPlan(actorId, conditions, enables);
    if (!statusPlan.Succeeded())
    {
        return false;
    }

    for (ActorEventConditionEntry& entry : statusPlan.entries)
    {
        if (!entry.packet.has_value())
        {
            return false;
        }
        packets.push_back(std::move(*entry.packet));
    }

    return true;
}

bool appendQuestGraphicPacket(
    std::vector<protocol::SubPacket>& packets,
    std::uint32_t                     actorId,
    std::int32_t                      iconCode,
    std::uint32_t                     timestamp)
{
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorQuestGraphicPacket(actorId, iconCode, timestamp);
    if (!packet.has_value())
    {
        return false;
    }

    packets.push_back(std::move(*packet));
    return true;
}

[[nodiscard]] std::int32_t iconCodeForGraphic(QuestFlagGraphic graphic)
{
    switch (graphic)
    {
        case QuestFlagGraphic::Map:
            return protocol::map::kSetActorQuestGraphicQuest;
        case QuestFlagGraphic::Plate:
            return protocol::map::kSetActorQuestGraphicQuestImportant;
        case QuestFlagGraphic::Hide:
            return protocol::map::kSetActorQuestGraphicNoGraphic;
        case QuestFlagGraphic::None:
        default:
            return protocol::map::kSetActorQuestGraphicNone;
    }
}

} // namespace

QuestEnpcBroadcast BuildQuestEnpcUpdateBroadcast(
    std::uint32_t                     actorId,
    const ActorEventConditions&       conditions,
    QuestFlagGraphic                  flagGraphic,
    const ActorEventConditionEnables& enables,
    std::uint32_t                     timestamp)
{
    QuestEnpcBroadcast broadcast;
    if (!appendStatusPackets(broadcast.packets, actorId, conditions, enables) || !appendQuestGraphicPacket(
                                                                                     broadcast.packets,
                                                                                     actorId,
                                                                                     iconCodeForGraphic(flagGraphic),
                                                                                     timestamp))
    {
        broadcast.error = QuestEnpcBroadcastError::PacketBuildFailed;
        broadcast.packets.clear();
    }

    return broadcast;
}

QuestEnpcBroadcast BuildQuestEnpcGraphicBroadcast(
    std::uint32_t    actorId,
    QuestFlagGraphic flagGraphic,
    std::uint32_t    timestamp)
{
    QuestEnpcBroadcast broadcast;
    if (!appendQuestGraphicPacket(
            broadcast.packets, actorId, iconCodeForGraphic(flagGraphic), timestamp))
    {
        broadcast.error = QuestEnpcBroadcastError::PacketBuildFailed;
        broadcast.packets.clear();
    }

    return broadcast;
}

QuestEnpcBroadcast BuildQuestEnpcClearBroadcast(
    std::uint32_t               actorId,
    const ActorEventConditions& conditions,
    bool                        pushEnabledByDefault,
    std::uint32_t               timestamp)
{
    QuestEnpcBroadcast broadcast;
    if (!appendStatusPackets(
            broadcast.packets,
            actorId,
            conditions,
            // Talk, notice and emote return to the class defaults; the push
            // trigger returns to the registry entry's pushEnabledByDefault.
            ActorEventConditionEnables{ true, true, true, pushEnabledByDefault }) ||
        !appendQuestGraphicPacket(
            broadcast.packets,
            actorId,
            protocol::map::kSetActorQuestGraphicNone,
            timestamp))
    {
        broadcast.error = QuestEnpcBroadcastError::PacketBuildFailed;
        broadcast.packets.clear();
    }

    return broadcast;
}

} // namespace bahamut::map
