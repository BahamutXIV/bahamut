#include "weapon_skill.h"
#include "battle/battle_action_reader.h"
#include "command/action_owner.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace bahamut::map
{
namespace
{

#include "weapon_skill.generated.inc"

}

std::span<const WeaponSkill> GetWeaponSkills()
{
    return kDefinitions;
}

const WeaponSkill* FindWeaponSkill(std::uint32_t id)
{
    const auto found = std::lower_bound(kDefinitions.begin(), kDefinitions.end(), id, [](const WeaponSkill& entry, std::uint32_t value)
                                        {
                                            return entry.id < value;
                                        });
    return found != kDefinitions.end() && found->id == id ? &*found : nullptr;
}

std::vector<WeaponSkill> LoadWeaponSkillsList()
{
    std::vector<WeaponSkill> definitions;
    for (auto& row : ReadBattleActionRows("weaponskill", ActionOwner::WeaponSkill, BattleCommandType::WeaponSkill))
    {
        ApplyGeneratedSpec(row.battle, FindWeaponSkill(row.id)->battle);
        definitions.push_back(WeaponSkill{ row.id, row.classId, row.level, std::move(row.battle) });
    }
    return definitions;
}

} // namespace bahamut::map
