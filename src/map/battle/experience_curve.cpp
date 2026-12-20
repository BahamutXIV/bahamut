#include "experience_curve.h"

#include <algorithm>
#include <limits>

namespace bahamut::map
{

const LevelGrowthEntry* LevelGrowth::ForLevel(const std::int16_t level) const noexcept
{
    if (level < 1 || level > kMaxSkillLevel)
    {
        return nullptr;
    }

    const LevelGrowthEntry& entry = entries[static_cast<std::size_t>(level - 1)];
    return entry.level == level ? &entry : nullptr;
}

bool LevelGrowth::Valid() const noexcept
{
    for (std::size_t index = 0; index < entries.size(); ++index)
    {
        const LevelGrowthEntry& entry         = entries[index];
        const std::int16_t      expectedLevel = static_cast<std::int16_t>(index + 1);
        if (entry.level != expectedLevel || entry.expToNext <= 0)
        {
            return false;
        }

        if (entry.bonus.has_value() &&
            (*entry.bonus <= 0 || *entry.bonus > std::numeric_limits<std::uint8_t>::max()))
        {
            return false;
        }
        if (entry.cap.has_value() &&
            (*entry.cap <= 0 || *entry.cap > std::numeric_limits<std::uint8_t>::max()))
        {
            return false;
        }
        const bool earlyLevel = expectedLevel < 10;
        if (entry.bonus.has_value() != !earlyLevel ||
            entry.cap.has_value() != !earlyLevel)
        {
            return false;
        }
    }

    return true;
}

SkillLevelUpResult LevelUpIfThresholdCrossed(
    const std::int16_t level,
    const std::int32_t skillPoint,
    const LevelGrowth& growth)
{
    std::int16_t lvl    = std::max<std::int16_t>(level, 1);
    std::int32_t sp     = std::max<std::int32_t>(skillPoint, 0);
    std::int16_t gained = 0;

    while (lvl < kMaxSkillLevel)
    {
        const LevelGrowthEntry* entry = growth.ForLevel(lvl);
        if (entry == nullptr || sp < entry->expToNext)
        {
            break;
        }
        sp -= entry->expToNext;
        ++lvl;
        ++gained;
    }

    if (lvl >= kMaxSkillLevel)
    {
        sp = 0;
    }

    return SkillLevelUpResult{ lvl, sp, gained };
}

} // namespace bahamut::map
