#pragma once

#include "actor_event_conditions.h"
#include "protocol/sub_packet.h"
#include "quest_state.h"

#include <cstdint>
#include <vector>

namespace bahamut::map
{

enum class QuestEnpcBroadcastError
{
    None,
    PacketBuildFailed
};

struct QuestEnpcBroadcast
{
    QuestEnpcBroadcastError          error = QuestEnpcBroadcastError::None;
    std::vector<protocol::SubPacket> packets;

    [[nodiscard]] bool Succeeded() const
    {
        return error == QuestEnpcBroadcastError::None;
    }
};

[[nodiscard]] QuestEnpcBroadcast BuildQuestEnpcUpdateBroadcast(
    std::uint32_t                     actorId,
    const ActorEventConditions&       conditions,
    QuestFlagGraphic                  flagGraphic,
    const ActorEventConditionEnables& enables,
    std::uint32_t                     timestamp = 0);

// Restores the actor's configured talk, notice and emote conditions when a
// quest drops it, and clears its quest graphic. The push trigger returns to
// the registry entry's pushEnabledByDefault: armed for the entries that set
// it (the Sands doors, whose class ships the push armed), disarmed otherwise.
[[nodiscard]] QuestEnpcBroadcast BuildQuestEnpcClearBroadcast(
    std::uint32_t               actorId,
    const ActorEventConditions& conditions,
    bool                        pushEnabledByDefault = false,
    std::uint32_t               timestamp            = 0);

// Refreshes only the marker; replaying condition toggles would clobber script state.
[[nodiscard]] QuestEnpcBroadcast BuildQuestEnpcGraphicBroadcast(
    std::uint32_t    actorId,
    QuestFlagGraphic flagGraphic,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::map
