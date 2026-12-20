#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace bahamut::common
{

// Reads a process environment variable. Returns the value (which may be the
// empty string) when the variable is set, or nullopt when it is unset.
// Wraps std::getenv so the MSVC C4996 "unsafe" deprecation is suppressed in
// exactly one place instead of at every call site, and callers get an owning
// std::string rather than a raw pointer into the environment block.
[[nodiscard]] std::optional<std::string> GetEnv(std::string_view name);

// Resolves a listener bind address: returns the BAHAMUT_BIND_HOST
// environment variable when it is set to a non-empty value, otherwise
// defaultAddress. This lets a container bind 0.0.0.0 (so a published port
// is reachable) without changing the tracked loopback default that native
// runs rely on.
[[nodiscard]] std::string ResolveBindHost(std::string_view defaultAddress);

} // namespace bahamut::common
