#pragma once

#include "actor/character_state.h"

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace bahamut::map
{

struct TonicStatusSnapshotRecord
{
    std::uint32_t              sourceCharacterId                 = 0U;
    std::uint64_t              sourceRegistrationGeneration      = 0U;
    std::uint64_t              sourceWorldRegistrationGeneration = 0U;
    std::uint64_t              eventGeneration                   = 0U;
    bool                       sourceRole                        = false;
    bool                       recipientRole                     = false;
    bool                       protectRecipientRole              = false;
    bool                       shellRecipientRole                = false;
    bool                       cleanseRecipientRole              = false;
    std::vector<std::uint32_t> cleanseStatusIds;
    bool                       operator==(const TonicStatusSnapshotRecord&) const = default;
};

struct TonicStatusValidationSnapshot
{
    std::uint32_t                                                               characterId                 = 0U;
    std::uint64_t                                                               registrationGeneration      = 0U;
    std::uint64_t                                                               worldRegistrationGeneration = 0U;
    std::optional<CharacterStatusEffect>                                        medicated;
    std::optional<CharacterStatusEffect>                                        weakness;
    std::optional<CharacterStatusEffect>                                        brinkOfDeath;
    std::optional<CharacterStatusEffect>                                        protect;
    std::vector<TonicStatusSnapshotRecord>                                      records;
    std::optional<CharacterStatusEffect>                                        shell;
    std::vector<std::pair<std::uint32_t, std::optional<CharacterStatusEffect>>> cleanse;
};

} // namespace bahamut::map
