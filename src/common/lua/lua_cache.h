#pragma once

// Per-dispatch function cache owned by the map Lua runtime.
// Misses are cached, and hot reload clears the cache wholesale.

#include <sol/sol.hpp>

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace bahamut::lua
{

namespace detail
{

struct TransparentStringHash
{
    using is_transparent = void;

    [[nodiscard]] std::size_t operator()(std::string_view value) const noexcept
    {
        return std::hash<std::string_view>{}(value);
    }
};

} // namespace detail

class LuaCache
{
public:
    // Returns a stored function or nil for a miss or cached negative.
    [[nodiscard]] sol::reference Find(std::string_view key) const;

    // Null means uncached; an invalid referenced entry means cached negative.
    // Never convert an invalid entry to sol::function.
    [[nodiscard]] const sol::reference* FindEntry(std::string_view key) const;

    void Store(std::string key, sol::reference value);
    void Clear();

    // Single-threaded scratch storage; copy keys before nested resolution.
    [[nodiscard]] std::string& KeyBuffer()
    {
        return keyBuffer_;
    }

private:
    std::unordered_map<
        std::string,
        sol::reference,
        detail::TransparentStringHash,
        std::equal_to<>>
                entries_;
    std::string keyBuffer_;
};

} // namespace bahamut::lua
