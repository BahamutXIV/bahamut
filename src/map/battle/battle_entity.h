#pragma once

#include "data/enums/modifier.h"

#include <cstdint>

namespace bahamut::map
{

struct CharacterPosition;
class BattleCommandStateMachine;
class StatusEffectContainer;

// Upper bound on a single damage, heal or potency amount.
inline constexpr std::uint32_t kMaxBattleAmount = 9999U;

class BattleEntity
{
public:
    virtual ~BattleEntity() = default;

    std::uint16_t strength                = 0;
    std::uint16_t vitality                = 0;
    std::uint16_t dexterity               = 0;
    std::uint16_t intelligence            = 0;
    std::uint16_t mind                    = 0;
    std::uint16_t piety                   = 0;
    std::uint16_t fireResistance          = 0;
    std::uint16_t iceResistance           = 0;
    std::uint16_t windResistance          = 0;
    std::uint16_t earthResistance         = 0;
    std::uint16_t lightningResistance     = 0;
    std::uint16_t waterResistance         = 0;
    std::uint16_t accuracy                = 0;
    std::uint16_t evasion                 = 0;
    std::uint16_t attack                  = 0;
    std::uint16_t defense                 = 0;
    std::uint16_t criticalHitRating       = 0;
    std::uint16_t criticalHitEvasion      = 0;
    std::uint16_t criticalHitAttackPower  = 0;
    std::uint16_t criticalHitResilience   = 0;
    std::uint16_t attackMagicPotency      = 0;
    std::uint16_t attackMagicPotencyBonus = 0;
    std::uint16_t healingMagicPotency     = 0;
    std::uint16_t enhancementMagicPotency = 0;
    std::uint16_t enfeeblingMagicPotency  = 0;
    std::uint16_t magicAccuracy           = 0;
    std::uint16_t magicEvasion            = 0;
    std::uint16_t craftsmanship           = 0;
    std::uint16_t magicCraftsmanship      = 0;
    std::uint16_t control                 = 0;
    std::uint16_t gathering               = 0;
    std::uint16_t output                  = 0;
    std::uint16_t perception              = 0;

    [[nodiscard]] virtual std::uint32_t ActorId() const noexcept = 0;

    [[nodiscard]] virtual std::uint32_t Hp() const noexcept              = 0;
    [[nodiscard]] virtual std::uint32_t HpMax() const noexcept           = 0;
    virtual void                        SetHp(std::uint32_t hp) noexcept = 0;

    [[nodiscard]] virtual BattleCommandStateMachine&       BattleCommands() noexcept       = 0;
    [[nodiscard]] virtual const BattleCommandStateMachine& BattleCommands() const noexcept = 0;

    [[nodiscard]] virtual StatusEffectContainer&       StatusEffects() noexcept       = 0;
    [[nodiscard]] virtual const StatusEffectContainer& StatusEffects() const noexcept = 0;

    [[nodiscard]] virtual bool IsKO() const noexcept = 0;
};

namespace battle
{

struct CombatHitbox
{
    double radius     = 0.0;
    double halfLength = 0.0;
};

[[nodiscard]] double HorizontalDistance(
    const CharacterPosition& source, const CharacterPosition& target) noexcept;
[[nodiscard]] double GetAttackRange(
    const CharacterPosition& source,
    const CharacterPosition& target,
    double                   baseRange,
    const CombatHitbox&      sourceHitbox,
    const CombatHitbox&      targetHitbox) noexcept;
[[nodiscard]] bool WithinAutoAttackHeight(
    const CharacterPosition& source, const CharacterPosition& target) noexcept;

// Retail refused a swing with the attacker's back turned and allowed one at 76.5 degrees
// off [RCAP]; the half-angle between those is [DESIGN].
inline constexpr double kFacingHalfAngleRadians = 1.5707963267948966;

// Whether the target's centre lies within halfAngle of the source's facing. Rotation 0
// faces +Z and pi/2 faces +X.
[[nodiscard]] bool IsFacingTarget(
    const CharacterPosition& source,
    const CharacterPosition& target,
    double                   halfAngleRadians = kFacingHalfAngleRadians) noexcept;

} // namespace battle

} // namespace bahamut::map
