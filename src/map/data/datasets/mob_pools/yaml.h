#pragma once

#include "dataset.h"
#include "yaml_parser.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map::data::pools::wire
{

// Reads an optional modifiers list. A row names the modifier id, its signed
// value and whether the id belongs to the mob-modifier vocabulary; the zone mob
// dataset reads its per-spawn rows through the same function.
inline std::vector<Modifier> ReadModifiers(const yaml::Node& node)
{
    std::vector<Modifier> result;
    if (!node || node.IsNull())
    {
        return result;
    }
    if (!node.IsSequence())
    {
        throw std::runtime_error("modifiers: expected YAML sequence");
    }
    std::set<std::pair<std::uint16_t, bool>> keys;
    for (std::size_t index = 0; index < node.size(); ++index)
    {
        const std::string locator = "modifiers[" + std::to_string(index) + "]";
        const auto        row     = node[index];
        try
        {
            yaml::Fields(row, { "id", "value", "is_mob_mod" });
            Modifier modifier;
            modifier.id            = yaml::Required<std::uint16_t>(row, "id");
            modifier.value         = yaml::Required<std::int32_t>(row, "value");
            modifier.isMobModifier = yaml::Value<bool>(row, "is_mob_mod", false);
            if (modifier.id == 0 || !keys.emplace(modifier.id, modifier.isMobModifier).second)
            {
                throw std::runtime_error("expected a nonzero id that is not repeated for its kind");
            }
            result.push_back(modifier);
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(locator + ": " + error.what());
        }
    }
    return result;
}

} // namespace bahamut::map::data::pools::wire
