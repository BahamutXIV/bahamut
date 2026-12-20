#include "battle_command_request.h"

#include <algorithm>

namespace bahamut::map
{

protocol::map::CommandResult ToWireCommandResult(
    const ActionResult& result) noexcept
{
    protocol::map::CommandResult wire;
    wire.targetId          = result.targetActorId;
    wire.amount            = result.amount;
    wire.worldMasterTextId = result.worldMasterTextId;
    wire.effectId          = result.effectId;
    wire.param             = result.param;
    wire.hitNum            = result.hitNum;
    return wire;
}

namespace
{

inline constexpr std::uint32_t kHitEffectTypeBit = 8U << 24;               // HIT_EFFECT_TYPE
inline constexpr std::uint32_t kRecoilLv2Bit     = 1U << 0;                // RECOIL_LV2
inline constexpr std::uint32_t kCriticalHitBits  = (1U << 0) | (1U << 1);  // CRITICAL_HIT
inline constexpr std::uint32_t kEvadeBit         = 1U << 9;                // EVADE
inline constexpr std::uint32_t kHitBits          = (1U << 9) | (1U << 10); // HIT
// Landed hits carry bit 3 on retail rows (hit 0x08000608,
// crit 0x0800060b); crits add the recoil pair, not bit 11.
inline constexpr std::uint32_t kLandedVisualBit = 1U << 3;
// Retail parry rows read 0x08000E04 and block rows 0x08001004: both carry bit 2.
inline constexpr std::uint32_t kDefendedVisualBit = 1U << 2;
inline constexpr std::uint32_t kParryBits         = (1U << 9) | (1U << 10) | (1U << 11) | kDefendedVisualBit; // PARRY
inline constexpr std::uint32_t kBlockBits         = (1U << 12) | kDefendedVisualBit;                          // BLOCK

} // namespace

std::uint16_t PhysicalHitTextId(ActionResolution resolution) noexcept
{
    switch (resolution)
    {
        case ActionResolution::Miss:
            return 30311;
        case ActionResolution::Evade:
            return 30310;
        case ActionResolution::Parry:
            return 30308;
        case ActionResolution::Block:
            return 30306;
        case ActionResolution::Hit:
            return 30301;
        case ActionResolution::Critical:
            return 30302;
        case ActionResolution::Resist:
            return 0;
    }
    return 0;
}

std::uint32_t PhysicalHitEffectId(
    ActionResolution resolution,
    std::uint16_t    amount,
    std::uint32_t    defenderMaxHp) noexcept
{
    std::uint32_t effect = kHitEffectTypeBit;

    if (resolution == ActionResolution::Critical)
    {
        effect |= kCriticalHitBits;
    }
    else
    {
        const double percentDealt =
            100.0 * static_cast<double>(amount) /
            static_cast<double>(std::max<std::uint32_t>(defenderMaxHp, 1U));
        if (percentDealt > 5.0)
        {
            effect |= kRecoilLv2Bit;
        }
    }

    switch (resolution)
    {
        case ActionResolution::Miss:
            break;
        case ActionResolution::Evade:
            effect |= kEvadeBit;
            break;
        case ActionResolution::Parry:
            effect |= kParryBits;
            break;
        case ActionResolution::Block:
            effect |= kBlockBits;
            break;
        case ActionResolution::Hit:
        case ActionResolution::Critical:
            effect |= kHitBits | kLandedVisualBit;
            break;
        case ActionResolution::Resist:
            break;
    }

    return effect;
}

void PopulateHitFields(ActionResult& row, std::uint32_t defenderMaxHp) noexcept
{
    const ActionResolution resolution =
        row.amount == 0U && row.resolution != ActionResolution::Block &&
                row.resolution != ActionResolution::Parry && row.resolution != ActionResolution::Evade
            ? ActionResolution::Miss
            : row.resolution;
    row.worldMasterTextId = PhysicalHitTextId(resolution);
    row.effectId          = PhysicalHitEffectId(resolution, row.amount, defenderMaxHp);
    // Text param is the hit direction on physical rows: xivl-captures:studies/battle-result-backfit/derived/battle-result-rows.csv
    // (text_param on ids 30301, 30302, 30306, 30308, 30311). Evade 30310 has no retail row.
    const bool directional = resolution != ActionResolution::Evade && resolution != ActionResolution::Resist;
    if (!row.hasResultFields && row.param == 0U && row.hitDirection != 0U && directional)
    {
        row.param = row.hitDirection;
    }
}

void PopulateHealFields(ActionResult& row, bool recipientIsCaster) noexcept
{
    // Cure recovery rows: xivl-captures:studies/battle-result-backfit/derived/battle-result-rows.csv:176-178
    // The other-target effect rests on one retail row. Critical heals use the same effect pending retail evidence.
    row.worldMasterTextId = 30320U;
    row.effectId          = recipientIsCaster ? 0x30000102U : 0x30000103U;
}

} // namespace bahamut::map
