#pragma once

#include "data/loader.h"
#include "mob/mob_parts.h"

namespace bahamut::test
{

inline void LoadShippedMobPartRules()
{
    static const auto rules = map::DecodeMobPartRules(map::data::ReadFile("data/mob_part_rules.yaml"));
    map::SetMobPartRules(rules);
}

} // namespace bahamut::test
