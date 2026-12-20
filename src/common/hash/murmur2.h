#pragma once

#include <cstdint>
#include <string_view>

namespace bahamut::hash
{

// MurmurHash2 (retail's client-side property/binding id hash). Shared by
// every game-state property lookup that hashes a work-property path string
// into the wire id the client expects.
[[nodiscard]] std::uint32_t MurmurHash2(std::string_view key, std::uint32_t seed = 0);

} // namespace bahamut::hash
