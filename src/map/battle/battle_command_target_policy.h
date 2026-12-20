#pragma once

#include "battle/battle_command_registry.h"
#include "battle/raise.h"

#include <cstdint>

namespace bahamut::map
{

// Client ValidTarget bits stored in sql/actions.sql. Only the subset needed for the
// commands handled here is interpreted; unknown bits stay unknown.
inline constexpr std::uint16_t kValidTargetSelf       = 0x0001U;
inline constexpr std::uint16_t kValidTargetSelfOnly   = 0x0002U;
inline constexpr std::uint16_t kValidTargetParty      = 0x0004U;
inline constexpr std::uint16_t kValidTargetPartyOnly  = 0x0008U;
inline constexpr std::uint16_t kValidTargetAlly       = 0x0010U;
inline constexpr std::uint16_t kValidTargetAllyOnly   = 0x0020U;
inline constexpr std::uint16_t kValidTargetEnemy      = 0x0100U;
inline constexpr std::uint16_t kValidTargetEnemyOnly  = 0x0200U;
inline constexpr std::uint16_t kValidTargetCorpse     = 0x1000U;
inline constexpr std::uint16_t kValidTargetCorpseOnly = 0x2000U;

[[nodiscard]] inline BattleCommandTargetPolicy ResolveBattleCommandTargetPolicy(
    const BattleCommandSpec& spec) noexcept
{
    // A leaf-declared policy wins over the catalog bits it was written to correct.
    if (spec.targetPolicy.has_value())
    {
        return *spec.targetPolicy;
    }
    // Self-targeted commands (main_target 31) resolve against the caster.
    // HP-only self actions carry no statusId, so the policy keys off
    // mainTarget alone, not status linkage.
    if (spec.mainTarget == 31U)
    {
        return BattleCommandTargetPolicy::Self;
    }
    const std::uint16_t valid = spec.validTarget;
    if (valid != 0U)
    {
        const bool corpse   = (valid & (kValidTargetCorpse | kValidTargetCorpseOnly)) != 0U;
        const bool enemy    = (valid & (kValidTargetEnemy | kValidTargetEnemyOnly)) != 0U;
        const bool friendly = (valid &
                               (kValidTargetSelf | kValidTargetSelfOnly | kValidTargetParty |
                                kValidTargetPartyOnly | kValidTargetAlly | kValidTargetAllyOnly)) != 0U;
        if (corpse)
        {
            return BattleCommandTargetPolicy::FriendlyKO;
        }
        if (friendly && !enemy)
        {
            return BattleCommandTargetPolicy::FriendlyAlive;
        }
        if (enemy)
        {
            return BattleCommandTargetPolicy::HostileAlive;
        }
    }
    return BattleCommandTargetPolicy::HostileAlive;
}

// Whether an area fans out to allies. A self-cast circle whose valid targets
// are friendly only (songs, Battle Voice, Tranquility) reaches the party,
// not the caster's enemies.
[[nodiscard]] inline bool IsFriendlyAoe(const BattleCommandSpec& spec) noexcept
{
    const BattleCommandTargetPolicy policy = ResolveBattleCommandTargetPolicy(spec);
    if (policy == BattleCommandTargetPolicy::FriendlyAlive)
    {
        return true;
    }
    const std::uint16_t valid = spec.validTarget;
    return policy == BattleCommandTargetPolicy::Self &&
           (valid & (kValidTargetParty | kValidTargetPartyOnly | kValidTargetAlly | kValidTargetAllyOnly)) != 0U &&
           (valid & (kValidTargetEnemy | kValidTargetEnemyOnly)) == 0U;
}

// Whether the caster may stand in for a friendly command's target, as the
// client's sub-target cursor does: the command's valid targets include self.
[[nodiscard]] inline bool AcceptsSelfAsSubTarget(const BattleCommandSpec& spec) noexcept
{
    return (spec.validTarget & (kValidTargetSelf | kValidTargetSelfOnly)) != 0U;
}

} // namespace bahamut::map
