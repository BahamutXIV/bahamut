#include "quest_state.h"

namespace bahamut::map
{

QuestFlagGraphic QuestFlagGraphicFromByte(std::uint8_t value)
{
    switch (value)
    {
        case 1:
            return QuestFlagGraphic::Map;
        case 2:
            return QuestFlagGraphic::Plate;
        case 3:
            return QuestFlagGraphic::Hide;
        default:
            return QuestFlagGraphic::None;
    }
}

bool QuestEnpc::IsChanged(const QuestEnpc& other) const
{
    return questFlagType != other.questFlagType || isSpawned != other.isSpawned || isTalkEnabled != other.isTalkEnabled || isEmoteEnabled != other.isEmoteEnabled || isPushEnabled != other.isPushEnabled;
}

QuestEnpcKey KeyOf(const QuestEnpc& enpc)
{
    return QuestEnpcKey{ enpc.actorClassId, enpc.uniqueId };
}

AddEnpcOutcome QuestState::AddEnpc(const QuestEnpc& enpc)
{
    const QuestEnpcKey key = KeyOf(enpc);

    auto staleIt = old.find(key);
    if (staleIt != old.end())
    {
        const QuestEnpc previous = staleIt->second;
        old.erase(staleIt);
        current[key] = enpc;
        if (previous.IsChanged(enpc))
        {
            return AddEnpcOutcome{ AddEnpcOutcomeKind::Updated, enpc };
        }
        return AddEnpcOutcome{ AddEnpcOutcomeKind::Unchanged, enpc };
    }

    current[key] = enpc;
    return AddEnpcOutcome{ AddEnpcOutcomeKind::New, enpc };
}

const QuestEnpc* QuestState::GetEnpc(std::uint32_t actorClassId, std::string_view uniqueId) const
{
    const auto found = current.find(QuestEnpcKey{ actorClassId, std::string(uniqueId) });
    return found != current.end() ? &found->second : nullptr;
}

bool QuestState::HasEnpc(std::uint32_t actorClassId, std::string_view uniqueId) const
{
    return GetEnpc(actorClassId, uniqueId) != nullptr;
}

const QuestEnpc* QuestState::FindEnpcForActor(std::uint32_t actorClassId, std::string_view actorUniqueId) const
{
    if (!actorUniqueId.empty())
    {
        if (const QuestEnpc* alias = GetEnpc(actorClassId, actorUniqueId))
        {
            return alias;
        }
    }
    return GetEnpc(actorClassId);
}

void QuestState::BeginSequenceSwap()
{
    old = std::move(current);
    current.clear();
    recentlyPushed.clear();
}

std::vector<QuestEnpc> QuestState::DrainStaleEnpcs()
{
    std::vector<QuestEnpc> drained;
    drained.reserve(old.size());
    for (auto& [key, enpc] : old)
    {
        drained.push_back(enpc);
    }
    old.clear();
    return drained;
}

void QuestState::MarkRecentlyPushed(std::uint32_t actorClassId, std::string_view uniqueId)
{
    recentlyPushed.insert(QuestEnpcKey{ actorClassId, std::string(uniqueId) });
}

bool QuestState::WasRecentlyPushed(std::uint32_t actorClassId, std::string_view uniqueId) const
{
    return recentlyPushed.contains(QuestEnpcKey{ actorClassId, std::string(uniqueId) });
}

std::uint32_t QuestActorIdFromId(std::uint32_t questId)
{
    return kQuestActorIdPrefix | (questId & kQuestIdMask);
}

std::uint32_t QuestIdFromActorId(std::uint32_t actorId)
{
    return actorId & kQuestIdMask;
}

} // namespace bahamut::map
