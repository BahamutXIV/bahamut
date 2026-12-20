#pragma once

#include "actor_event_conditions.h"

#include <optional>
#include <string_view>

namespace bahamut::map
{

// Accepts JSON-encoded numbers and booleans used by existing actor rows.
[[nodiscard]] std::optional<ActorEventConditions> ParseActorEventConditions(
    std::string_view json);

} // namespace bahamut::map
