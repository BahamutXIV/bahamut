#include <cstddef>

#include "data/module_content.h"

// Compile-time checks of the generated module tables. They hold whatever the
// manifest lists, so a build with modules listed also compiles.
namespace
{

namespace content = bahamut::content;

template <typename Table>
[[nodiscard]] consteval std::size_t CountRows(const Table& table)
{
    std::size_t count = 0;
    for ([[maybe_unused]] const auto& row : table)
    {
        ++count;
    }
    return count;
}

// Iterating each table, empty or not, is a constant expression.
static_assert(CountRows(content::kEnabledModules) == content::kEnabledModules.size());
static_assert(CountRows(content::kModuleClasses) == content::kModuleClasses.size());
static_assert(CountRows(content::kModuleJobStones) == content::kModuleJobStones.size());
static_assert(CountRows(content::kModuleActions) == content::kModuleActions.size());
static_assert(CountRows(content::kModuleTraits) == content::kModuleTraits.size());
static_assert(CountRows(content::kModuleRatingTraits) == content::kModuleRatingTraits.size());

// An empty manifest, the default build, generates only empty tables.
static_assert(!content::kEnabledModules.empty() ||
              (content::kModuleClasses.empty() && content::kModuleJobStones.empty() &&
               content::kModuleActions.empty() && content::kModuleTraits.empty() &&
               content::kModuleRatingTraits.empty()));

// Id 0 is outside every module range and class 2 is retail, so no listed
// module can make these lookups succeed.
static_assert(content::FindModuleClass(0) == nullptr);
static_assert(content::FindModuleClass(2) == nullptr);
static_assert(content::FindModuleAction(0) == nullptr);
static_assert(content::FindModuleTrait(0) == nullptr);
static_assert(!content::ModuleEnabled(""));

} // namespace
