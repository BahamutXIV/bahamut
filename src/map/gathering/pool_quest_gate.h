#pragma once

#include "actor/character_state.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::map
{

// Quest-only pool rows stay out of the weighted pick until the character
// holds that quest at the row's phase or later.
[[nodiscard]] inline bool IsPoolQuestGateOpen(
    std::span<const CharacterScenarioQuest> quests,
    const std::optional<std::uint32_t>&     requiredQuestId,
    std::uint32_t                           minPhase)
{
    if (!requiredQuestId)
    {
        return true;
    }
    return std::any_of(quests.begin(), quests.end(), [&](const CharacterScenarioQuest& quest)
                       {
                           return quest.questId == *requiredQuestId && quest.currentPhase >= minPhase;
                       });
}

} // namespace bahamut::map
