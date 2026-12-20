#include "ability.h"
#include "battle/battle_action_reader.h"
#include "command/action_owner.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace bahamut::map
{
namespace
{

#include "ability.generated.inc"

}

std::span<const Ability> GetAbilities()
{
    return kDefinitions;
}

const Ability* FindAbility(std::uint32_t id)
{
    const auto found = std::lower_bound(kDefinitions.begin(), kDefinitions.end(), id, [](const Ability& entry, std::uint32_t value)
                                        {
                                            return entry.id < value;
                                        });
    return found != kDefinitions.end() && found->id == id ? &*found : nullptr;
}

std::vector<Ability> LoadAbilitiesList()
{
    std::vector<Ability> definitions;
    for (auto& row : ReadBattleActionRows("ability", ActionOwner::Ability, BattleCommandType::Ability))
    {
        ApplyGeneratedSpec(row.battle, FindAbility(row.id)->battle);
        definitions.push_back(Ability{ row.id, row.classId, row.level, std::move(row.battle) });
    }
    return definitions;
}

} // namespace bahamut::map
