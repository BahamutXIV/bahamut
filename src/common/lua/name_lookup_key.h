#pragma once

#include <string>
#include <string_view>

namespace bahamut::lua
{

// GM name lookup key: ASCII apostrophes are dropped, runs of whitespace and
// underscores become one '_', the ends are trimmed, and letters are uppercased.
// "Limsa Lominsa" and "Limsa_Lominsa" key to "LIMSA_LOMINSA"; "Ul'dah" keys to "ULDAH".
// Other characters, hyphens included, are kept.
[[nodiscard]] std::string NameLookupKey(std::string_view name);

} // namespace bahamut::lua
