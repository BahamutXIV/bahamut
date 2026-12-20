#include "data/module_content.h"

#include <cstdint>
#include <cstdio>
#include <string_view>

namespace
{

namespace content = bahamut::content;

int failures = 0;

void Check(bool condition, const char* description)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAILED: %s\n", description);
        ++failures;
    }
}

[[nodiscard]] bool HasJobStoneFor(std::uint8_t classId)
{
    for (const content::ModuleJobStone& stone : content::kModuleJobStones)
    {
        if (stone.classId == classId)
        {
            return stone.jobId == 45 && stone.itemId == 2000900;
        }
    }
    return false;
}

[[nodiscard]] bool HasRatingTraitFor(std::uint8_t classId)
{
    for (const content::ModuleRatingTrait& trait : content::kModuleRatingTraits)
    {
        if (trait.classId == classId)
        {
            return trait.level == 12 && trait.accuracy == 8;
        }
    }
    return false;
}

} // namespace

// Expected values restate modules/example/module.yaml.
int main()
{
    Check(content::ModuleEnabled("example"), "example is a listed module");

    const content::ModuleClass* moduleClass = content::FindModuleClass(44);
    Check(moduleClass != nullptr, "class 44 is generated");
    if (moduleClass != nullptr)
    {
        Check(moduleClass->name == "Example Class", "class 44 keeps its name");
        Check(moduleClass->growthClass == 3 && moduleClass->equipmentJob == 16, "class 44 keeps its growth class and equipment job");
        Check(moduleClass->attributeGrowthMultipliers[4] == 0.9, "class 44 keeps its mind multiplier");
    }

    const content::ModuleAction* action = content::FindModuleAction(26000);
    Check(action != nullptr, "action 26000 is generated");
    if (action != nullptr)
    {
        Check(action->classId == 44 && action->family == "ability", "action 26000 keeps its class and family");
        Check(action->script == "modules/example/actions/example_action", "action 26000 keeps its script path");
    }

    const content::ModuleTrait* trait = content::FindModuleTrait(26001);
    Check(trait != nullptr && trait->classId == 44 && trait->level == 10, "trait 26001 is generated");
    Check(HasJobStoneFor(44), "class 44 has its job stone");
    Check(HasRatingTraitFor(44), "class 44 has its rating trait");

    return failures == 0 ? 0 : 1;
}
