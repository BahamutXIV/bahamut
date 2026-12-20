#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::common
{

// Strictly parses a decimal TCP port: the whole token must be numeric (no
// trailing garbage, no fractional part, no leading sign) and the value must
// fall in 1-65535. Mirrors the SQL_PORT parse idiom in db/database.cpp so a
// bind-port setting held as a non-numeric string is rejected rather than
// silently read back as some other port via a truthiness conversion.
[[nodiscard]] std::optional<std::uint16_t> ParseStrictPort(std::string_view text);

// Strictly parses an unsigned 32-bit integer: the whole token must be
// numeric (no trailing garbage, no fractional part, no leading sign).
// Mirrors ParseStrictPort's shape for settings held as env-typo strings
// that must fail rather than silently coerce via truthiness.
[[nodiscard]] std::optional<std::uint32_t> ParseStrictUint32(std::string_view text);

} // namespace bahamut::common
