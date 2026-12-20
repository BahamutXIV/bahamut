#include "utils/party_bonus.h"

#include <algorithm>

namespace bahamut::map
{

PartyBonus WantedPartyBonus(const std::uint16_t selfLevel, const std::span<const std::uint16_t> memberLevels)
{
    int counted = 0;
    for (const std::uint16_t level : memberLevels)
    {
        const int difference = static_cast<int>(level) - static_cast<int>(selfLevel);
        if (difference >= -kPartyBonusLevelsBelow && difference <= kPartyBonusLevelsAbove)
        {
            ++counted;
        }
    }
    counted = std::max(1, counted);
    if (counted >= kStrengthInNumbersMembers)
    {
        return PartyBonus::StrengthInNumbers;
    }
    return counted >= kComraderyMinMembers ? PartyBonus::Comradery : PartyBonus::None;
}

} // namespace bahamut::map
