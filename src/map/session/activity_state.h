#pragma once

#include "actor/character_state.h"
#include "crafting/synthesis_session.h"
#include "guildleve_journal.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::map
{

struct MapActorModifierState
{
    std::uint32_t actorId    = 0;
    std::uint32_t modifierId = 0;
    std::int32_t  value      = 0;
};

// The modifier deltas a status's onGain hook applied, kept so a loss whose
// onLose hook fails can still return the holder to its baseline. A failed gain
// leaves a marker so the matching loss skips the hook.
struct MapStatusModifierRecord
{
    bool                               gainFailed = false;
    std::vector<MapActorModifierState> deltas;
};

struct MapSynthesisTransaction
{
    crafting::SynthesisTransaction                 transaction;
    std::uint64_t                                  sessionGeneration;
    std::uint32_t                                  eventOwner;
    std::uint8_t                                   eventType;
    std::string                                    eventName;
    std::optional<LocalGuildleveCraftResultUpdate> localCraft;
    // Sheet rank of the recipe; 0 stands for the crafter's own level.
    int recipeLevel = 0;
};

struct QuestOutcomeReload
{
    std::uint32_t questId = 0;
    // An acceptance hold keeps the row to apply if the saved rows show a save.
    bool                   acceptance = false;
    CharacterScenarioQuest acceptedQuest;
};

struct MapCaravanResult
{
    std::uint32_t cargo      = 0;
    std::uint32_t company    = 0;
    std::uint32_t nameOffset = 0;
    std::uint32_t killCount  = 0;
    // Absolute targets make a retry safe after an uncertain achievement save.
    std::optional<std::array<std::uint32_t, 5>> achievementTargets;
};

} // namespace bahamut::map
