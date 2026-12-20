#include "mobskill.h"
#include "battle/battle_action_reader.h"
#include "command/action_owner.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace bahamut::map
{
namespace
{

#include "mobskill.generated.inc"

}

std::span<const MobSkill> GetMobSkills()
{
    return kDefinitions;
}

const MobSkill* FindMobSkill(std::uint32_t id)
{
    const auto found = std::lower_bound(kDefinitions.begin(), kDefinitions.end(), id, [](const MobSkill& entry, std::uint32_t value)
                                        {
                                            return entry.id < value;
                                        });
    return found != kDefinitions.end() && found->id == id ? &*found : nullptr;
}

std::vector<MobSkill> LoadMobSkillsList()
{
    std::vector<MobSkill> definitions;
    for (auto& row : ReadBattleActionRows("mobskill", ActionOwner::MobSkill, BattleCommandType::WeaponSkill))
    {
        const MobSkill* generated = FindMobSkill(row.id);
        ApplyGeneratedSpec(row.battle, generated->battle);
        definitions.push_back(MobSkill{ row.id, row.classId, row.level, std::move(row.battle), generated->name });
    }
    return definitions;
}

} // namespace bahamut::map
