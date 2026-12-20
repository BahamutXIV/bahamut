#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "actor/actor_event_conditions.h"
#include "actor/quest_state.h"

namespace bahamut::map
{

struct QuestEnpcRegistryEntry
{
    std::uint32_t actorClassId = 0;
    // Instance actors may require runtime lookup because their actor ids depend on spawn order.
    std::uint32_t            actorId = 0;
    std::string              uniqueId;
    std::vector<std::string> altUniqueIds;
    ActorEventConditions     conditions;
    QuestFlagGraphic         flagGraphic = QuestFlagGraphic::None;
    // The push state a quest clear broadcast restores. Set it only for a class
    // whose actor_class push condition ships isEnabled true.
    bool pushEnabledByDefault = false;
};

class QuestEnpcRegistry
{
public:
    QuestEnpcRegistry() = default;

    void Register(QuestEnpcRegistryEntry entry);

    [[nodiscard]] const QuestEnpcRegistryEntry* Lookup(std::uint32_t actorClassId) const;

    [[nodiscard]] std::size_t Size() const;

private:
    std::unordered_map<std::uint32_t, QuestEnpcRegistryEntry> entries_;
};

[[nodiscard]] QuestEnpcRegistry MakeStarterQuestEnpcRegistry();

inline constexpr std::uint32_t kQuestEnpcYdaActorClassId      = 1001000;
inline constexpr std::uint32_t kQuestEnpcPapalymoActorClassId = 1001500;

} // namespace bahamut::map
