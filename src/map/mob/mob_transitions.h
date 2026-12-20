#pragma once

#include <cstdint>

namespace bahamut::map
{

// Mob transition actions carry no definition; only their ids are routed.
[[nodiscard]] bool IsMobTransition(std::uint32_t id);

// Throws when a mob_transition catalog row is malformed or has an id outside
// the generated set. The rows are not retained.
void ValidateMobTransitionRows();

} // namespace bahamut::map
