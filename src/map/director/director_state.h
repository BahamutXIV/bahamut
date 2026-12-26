#pragma once

#include "actor/character_state.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::map
{

struct MapDirectorState
{
    std::uint32_t              directorId = 0;
    std::uint32_t              actorId    = 0;
    std::uint32_t              zoneId     = 0;
    std::string                scriptPath;
    std::uint64_t              contentGroupId = 0;
    std::vector<std::uint32_t> memberActorIds;
    bool                       hasContentGroup = false;
    bool                       isOwned         = false;
    bool                       isStarted       = false;
    bool                       spawnImmediate  = false;
    bool                       isLoginDirector = false;
    std::vector<std::uint8_t>  encodedCreateParams;
    std::vector<std::uint8_t>  encodedStartParams;

    struct Guildleve
    {
        enum class Phase
        {
            Created,
            Started,
            Completed,
            Failed
        };

        std::uint16_t guildleveId = 0;
        // Retail _onInit values: the row's border_id and the aetheryte sheet's location.
        std::uint32_t                             borderId           = 0;
        std::uint32_t                             aetheryteLocation  = 0;
        std::uint32_t                             selectedDifficulty = 0;
        std::uint32_t                             startTime          = 0;
        std::uint32_t                             completionTime     = 0;
        std::uint8_t                              signal             = 0;
        std::array<std::uint8_t, 4>               aimNum{};
        std::array<std::uint8_t, 4>               aimNumNow{};
        std::array<std::uint8_t, 4>               uiState{};
        std::array<CharacterPosition, 3>          markers{};
        Phase                                     phase        = Phase::Created;
        std::uint16_t                             attemptCount = 0;
        std::optional<CharacterRegionalGuildleve> pendingTerminalJournal;
        std::uint64_t                             terminalRetryAtMillis = 0;
        bool                                      endRequested          = false;
        // Whole seconds from the run start to the terminal save; completionTime stays absolute UTC.
        std::uint32_t elapsedSeconds = 0;

        // Row 5 of the Detect and Survive Directors, held so zone-in and helpers see it.
        struct DefenseClock
        {
            std::uint16_t seconds = 0;
            // Seconds from the run start to the update that set the clock.
            std::uint16_t startOffset                           = 0;
            bool          stopped                               = false;
            bool          operator==(const DefenseClock&) const = default;
        };

        std::optional<std::uint8_t> detectNumber{};
        // Row 5 of the Hunt Director.
        std::optional<std::uint8_t> searchNumber{};
        // Row 4 of the SweepEscort Director: the escorted ally's HP percent.
        std::optional<std::uint8_t> npcHp{};

        // Row 5 of the Round Director.
        struct RoundCount
        {
            std::uint8_t passed                              = 0;
            std::uint8_t total                               = 0;
            bool         operator==(const RoundCount&) const = default;
        };

        std::optional<RoundCount>   roundCount{};
        std::optional<DefenseClock> defenseClock{};

        // A shown row holds 1 while open and 2 once cleared. 0 hides it.
        void SetAimNumNow(const std::array<std::uint8_t, 4>& counts)
        {
            aimNumNow = counts;
            for (std::size_t index = 0; index < uiState.size(); ++index)
            {
                if (uiState[index] != 0)
                {
                    // Retail sends 2 with the count that reaches the target.
                    // xivl-captures:docs/guildleve-12487-observed-lifecycle.md
                    uiState[index] = aimNumNow[index] >= aimNum[index] ? 2 : 1;
                }
            }
        }
    };

    std::optional<Guildleve> guildleve;

    struct Behest
    {
        std::uint32_t returnAetheryteId = 0;
        // The site's objective circle is the 64-yalm marker instead of 32.
        bool wideMarker = false;
    };

    std::optional<Behest> behest;
    // Map-owned identity for this registration; never persisted or exposed to Lua.
    std::uint64_t registrationGeneration = 0;
    // A participant's copy of the owner's content director. It only projects the
    // director to the participant's client; the owner's copy runs the content.
    bool isParticipantMirror = false;
};

} // namespace bahamut::map
