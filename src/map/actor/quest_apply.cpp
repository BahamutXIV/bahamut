#include "quest_apply.h"

#include "quest_broadcast.h"

#include <utility>

namespace bahamut::map
{

QuestApplyOutcome ApplyQuestSetEnpc(
    Quest&                            quest,
    const QuestEnpc&                  enpc,
    std::optional<std::uint32_t>      actorId,
    const ActorEventConditions&       conditions,
    std::vector<protocol::SubPacket>& sink,
    std::uint32_t                     timestamp)
{
    QuestApplyOutcome    outcome;
    const AddEnpcOutcome added = quest.state.AddEnpc(enpc);
    outcome.addOutcomeKind     = added.kind;

    if (!actorId.has_value())
    {
        return outcome;
    }

    if (added.kind == AddEnpcOutcomeKind::Unchanged)
    {
        return outcome;
    }

    QuestEnpcBroadcast broadcast = BuildQuestEnpcUpdateBroadcast(
        *actorId,
        conditions,
        QuestFlagGraphicFromByte(enpc.questFlagType),
        ActorEventConditionEnables{
            enpc.isTalkEnabled, true, enpc.isEmoteEnabled, enpc.isPushEnabled },
        timestamp);
    if (!broadcast.Succeeded())
    {
        outcome.packetBuildFailed = true;
        return outcome;
    }

    outcome.packetsEmitted = broadcast.packets.size();
    for (protocol::SubPacket& packet : broadcast.packets)
    {
        sink.push_back(std::move(packet));
    }

    quest.state.MarkDirty();
    quest.state.MarkRecentlyPushed(enpc.actorClassId, enpc.uniqueId);
    return outcome;
}

} // namespace bahamut::map
