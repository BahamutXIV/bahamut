#pragma once

#include <string>
#include <string_view>

namespace bahamut::map
{

// Shortens an actor class name the way the client's generated actor names do
// ("Populace" -> "Ppl") and lowercases the first letter.
[[nodiscard]] std::string AbbreviateActorClassName(std::string_view className);

// Same for a zone name; a private area replaces the last letter with 'P'.
[[nodiscard]] std::string AbbreviateActorZoneName(
    std::string_view zoneName,
    bool             isPrivateArea);

} // namespace bahamut::map
