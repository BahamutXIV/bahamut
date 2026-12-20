#pragma once

#include "battle/battle_command_registry.h"
#include "command/command_acquisition.h"
#include "data/enums/action.h"
#include "map_runtime.h"

#include <array>
#include <cstdint>
#include <utility>

namespace bahamut::map
{

// Fixed catalog values for four actions, so tests that need no database still
// have a weaponskill, an ability-cost weaponskill and a spell to execute.
struct StarterActionSeed
{
    bahamut::Action   action;
    BattleCommandType commandType;
    std::uint16_t     tpCost;
    std::uint16_t     mpCost;
    std::uint32_t     animationId;
    std::uint32_t     recastSeconds;
    std::uint32_t     range;
};

inline constexpr std::array<StarterActionSeed, 4> kStarterActionSeeds = { {
    { bahamut::Action::FastBlade, BattleCommandType::WeaponSkill, 1000U, 0U, 0x120013FFU, 10U, 5U },
    { bahamut::Action::Phalanx, BattleCommandType::WeaponSkill, 250U, 0U, 0x12001020U, 5U, 5U },
    { bahamut::Action::HeavySwing, BattleCommandType::WeaponSkill, 1000U, 0U, 0x1200100EU, 10U, 5U },
    { bahamut::Action::Thunder, BattleCommandType::Magic, 0U, 75U, 0x010011F7U, 6U, 20U },
} };

[[nodiscard]] inline CommandAcquisition MakeStarterCommandAcquisition()
{
    CommandAcquisition result = MakeDeclaredCommandAcquisition();
    for (const StarterActionSeed& seed : kStarterActionSeeds)
    {
        result.Register(static_cast<std::uint32_t>(seed.action), { seed.recastSeconds });
    }
    return result;
}

[[nodiscard]] inline BattleCommandRegistry MakeStarterBattleCommandRegistry()
{
    BattleCommandRegistry registry = MakeDeclaredBattleCommandRegistry();
    for (const StarterActionSeed& seed : kStarterActionSeeds)
    {
        const auto        commandId = static_cast<std::uint32_t>(seed.action);
        BattleCommandSpec spec;
        spec.commandType   = seed.commandType;
        spec.tpCost        = seed.tpCost;
        spec.mpCost        = seed.mpCost;
        spec.animationId   = seed.animationId;
        spec.recastSeconds = seed.recastSeconds;
        spec.basePotency   = 100U;
        spec.range         = seed.range;
        spec.minRange      = 0U;
        spec.rangeHeight   = 10U;
        // A declared route keeps its script and metadata over the seed.
        if (const auto declared = registry.Lookup(commandId))
        {
            spec.commandType = declared->commandType;
            ApplyGeneratedSpec(spec, *declared);
        }
        registry.Register(commandId, std::move(spec));
    }
    return registry;
}

// A runtime that starts with the starter actions instead of an empty catalog.
class SeededMapRuntime : public MapRuntime
{
public:
    using MapRuntime::MapRuntime;

private:
    bool seeded_ = Seed();

    bool Seed()
    {
        BattleCommands() = MakeStarterBattleCommandRegistry();
        SetCommandAcquisition(MakeStarterCommandAcquisition());
        return true;
    }
};

} // namespace bahamut::map
