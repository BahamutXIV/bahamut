#pragma once

#include "actor/character_state.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::map
{

// First slot holding itemId with quality 1, a nonzero quantity and a server
// item id.
[[nodiscard]] std::optional<std::size_t> FindItemSlot(
    const CharacterItemPackage& itemPackage,
    std::uint32_t               itemId);

// Index of serverItemId within the first normal package; later packages are
// not searched.
[[nodiscard]] std::optional<std::size_t> FindNormalItemIndex(
    const CharacterCore& character,
    std::uint64_t        serverItemId);

} // namespace bahamut::map
