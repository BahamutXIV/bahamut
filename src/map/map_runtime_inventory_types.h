#pragma once

#include "actor/character_state.h"
#include "battle/raise.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::map
{

// Declarations in both MapRuntime and MapRuntimeInventory name these, so they
// live outside both classes.
struct NpcRepairEventContext
{
    std::uint64_t generation = 0;
    std::uint32_t owner      = 0;
    std::uint8_t  type       = 0;
    std::string   name;
    std::uint64_t coroutineId = 0;
    bool          unknown     = false;
};

struct InPlaceRaisePreparation
{
    bool                                 ko                 = false;
    bool                                 namedRowsUnique    = true;
    std::uint32_t                        characterId        = 0U;
    std::uint64_t                        pendingAt          = 0U;
    std::uint16_t                        hp                 = 0U;
    std::uint16_t                        mp                 = 0U;
    std::uint16_t                        tp                 = 0U;
    std::uint16_t                        hpMax              = 0U;
    std::uint16_t                        mpMax              = 0U;
    std::uint16_t                        hpMaxAfter         = 0U;
    std::uint16_t                        mpMaxAfter         = 0U;
    std::uint16_t                        mpAfter            = 0U;
    std::uint16_t                        actorState         = 0U;
    ClassId                              mainSkill          = kNoClassId;
    std::uint16_t                        mainSkillLevel     = 0U;
    std::uint32_t                        deathTimerMs       = 0U;
    std::uint64_t                        koLastTickMs       = 0U;
    std::int32_t                         levelTenModifier   = 0;
    std::uint64_t                        weaknessGeneration = 0U;
    std::uint64_t                        brinkGeneration    = 0U;
    std::optional<CharacterStatusEffect> weaknessBefore;
    std::optional<CharacterStatusEffect> brinkBefore;
    std::optional<CharacterStatusEffect> weaknessAfter;
    std::optional<CharacterStatusEffect> brinkAfter;
    RaisePenaltyPlan                     penalty;
};

struct TonicRaisePresentation
{
    std::vector<protocol::SubPacket> recipientSends;
    std::vector<protocol::SubPacket> statusSends;
    std::vector<protocol::SubPacket> statSends;
};

} // namespace bahamut::map
