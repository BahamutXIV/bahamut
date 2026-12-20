#pragma once

#include <array>
#include <cstdint>
#include <string_view>

// Content declared by the modules/<name>/module.yaml files of listed modules.
// tools/codegen/build_module_content.py validates and generates the tables.
namespace bahamut::content
{

struct ModuleClass
{
    std::uint8_t     id = 0;
    std::string_view name;
    std::string_view symbol;
    std::uint8_t     growthClass    = 0;
    std::uint8_t     equipmentClass = 0;
    // Zero when the class inherits no retail job's equipment.
    std::uint8_t equipmentJob = 0;
    std::uint8_t previewClass = 0;
    std::uint8_t maxLevel     = 0;
    std::int32_t hpBase       = 0;
    std::int32_t hpPerLevel   = 0;
    std::int32_t mpBase       = 0;
    std::int32_t mpPerLevel   = 0;
    // Strength, vitality, dexterity, intelligence, mind, piety. Zero keeps the
    // growth class value for that attribute.
    std::array<double, 6> attributeGrowthMultipliers{};
};

struct ModuleJobStone
{
    std::uint8_t     classId       = 0;
    std::uint8_t     jobId         = 0;
    std::uint8_t     minimumLevel  = 0;
    std::uint32_t    itemId        = 0;
    std::uint32_t    iconId        = 0;
    std::uint32_t    unlockQuestId = 0;
    std::string_view name;
};

struct ModuleAction
{
    std::uint32_t id      = 0;
    std::uint8_t  classId = 0;
    std::uint8_t  level   = 0;
    // "ability", "spell" or "weaponskill".
    std::string_view family;
    std::string_view script;
    // Zero when the action does not require the class's job.
    std::uint8_t jobId = 0;
};

struct ModuleTrait
{
    std::uint32_t id      = 0;
    std::uint8_t  classId = 0;
    std::uint8_t  level   = 0;
};

struct ModuleRatingTrait
{
    std::uint8_t classId       = 0;
    std::uint8_t level         = 0;
    std::int32_t attack        = 0;
    std::int32_t accuracy      = 0;
    std::int32_t criticalPower = 0;
};

} // namespace bahamut::content

#include "data/module_content.generated.h"

namespace bahamut::content
{

// Each lookup discards its loop when the table is empty, so no unreachable
// code is compiled for a build that lists no module.

[[nodiscard]] constexpr const ModuleClass* FindModuleClass(std::uint32_t id)
{
    if constexpr (!kModuleClasses.empty())
    {
        for (const ModuleClass& row : kModuleClasses)
        {
            if (row.id == id)
            {
                return &row;
            }
        }
    }
    return nullptr;
}

[[nodiscard]] constexpr const ModuleAction* FindModuleAction(std::uint32_t id)
{
    if constexpr (!kModuleActions.empty())
    {
        for (const ModuleAction& row : kModuleActions)
        {
            if (row.id == id)
            {
                return &row;
            }
        }
    }
    return nullptr;
}

[[nodiscard]] constexpr const ModuleTrait* FindModuleTrait(std::uint32_t id)
{
    if constexpr (!kModuleTraits.empty())
    {
        for (const ModuleTrait& row : kModuleTraits)
        {
            if (row.id == id)
            {
                return &row;
            }
        }
    }
    return nullptr;
}

[[nodiscard]] constexpr bool ModuleEnabled(std::string_view name)
{
    if constexpr (!kEnabledModules.empty())
    {
        for (std::string_view entry : kEnabledModules)
        {
            if (entry == name)
            {
                return true;
            }
        }
    }
    return false;
}

} // namespace bahamut::content
