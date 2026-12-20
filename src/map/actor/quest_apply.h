#pragma once

#include "actor_event_conditions.h"
#include "protocol/sub_packet.h"
#include "quest_state.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::map
{

struct QuestApplyOutcome
{
    std::size_t        packetsEmitted    = 0;
    bool               packetBuildFailed = false;
    AddEnpcOutcomeKind addOutcomeKind    = AddEnpcOutcomeKind::Unchanged;
};

// A missing actor still records quest state but emits no broadcast.
[[nodiscard]] QuestApplyOutcome ApplyQuestSetEnpc(
    Quest&                            quest,
    const QuestEnpc&                  enpc,
    std::optional<std::uint32_t>      actorId,
    const ActorEventConditions&       conditions,
    std::vector<protocol::SubPacket>& sink,
    std::uint32_t                     timestamp = 0);

} // namespace bahamut::map
