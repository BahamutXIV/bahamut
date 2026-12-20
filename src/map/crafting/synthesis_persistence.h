#pragma once

#include "actor/character_persistence.h"

#include <cstdint>

namespace bahamut::map
{

// Reconciles inventory and class progress under the existing character-row fence.
[[nodiscard]] CharacterLoadResult LoadSynthesisCharacterFenced(std::uint32_t characterId);

} // namespace bahamut::map
