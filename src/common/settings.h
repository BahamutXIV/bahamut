#pragma once

// Configuration root: executes settings/default/*.lua then settings/*.lua
// through a private Lua state and scrapes bahamut.settings.<domain>.<KEY>
// into a flat map, so C++ reads a plain value while the source of truth
// stays Lua tables consumers (and hot reload) can also see via Publish().

#include "log/log.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>

struct lua_State;

namespace bahamut::settings
{

using SettingsVariant = std::variant<bool, double, std::string>;

namespace detail
{

// Enables heterogeneous std::string_view lookups against a
// std::unordered_map<std::string, ...> without constructing a temporary
// std::string at every call site.
struct TransparentStringHash
{
    using is_transparent = void;

    [[nodiscard]] std::size_t operator()(std::string_view value) const noexcept
    {
        return std::hash<std::string_view>{}(value);
    }
};

[[nodiscard]] inline bool StringTruthiness(const std::string& value)
{
    return !value.empty() && value != "false" && value != "0";
}

// True when value (already truncated toward zero) is exactly representable in
// the integral type T. The bounds are built with ldexp rather than compared
// against numeric_limits<T>::max(): converting a 64-bit max to double rounds it
// UP to 2^63, so a `value <= max` test admits 2^63 itself and the cast that
// follows is undefined.
template <typename T>
[[nodiscard]] inline bool TruncatedDoubleFitsIntegral(double value)
{
    static_assert(std::is_integral_v<T>, "TruncatedDoubleFitsIntegral requires an integral T");

    if constexpr (std::is_signed_v<T>)
    {
        // digits excludes the sign bit, so this is 2^(N-1).
        const double bound = std::ldexp(1.0, std::numeric_limits<T>::digits);
        return value >= -bound && value < bound;
    }
    else
    {
        const double bound = std::ldexp(1.0, std::numeric_limits<T>::digits);
        return value >= 0.0 && value < bound;
    }
}

// Bumped by every Init() and Set(); Get<T> compares its per-key cache
// entry against this to know when to refresh.
extern std::atomic<std::uint64_t> generation;

} // namespace detail

using SettingsMap = std::unordered_map<
    std::string,
    SettingsVariant,
    detail::TransparentStringHash,
    std::equal_to<>>;

// Flat "<domain>.<KEY>" -> value map, rebuilt by Init() and mutated by Set().
// Unsynchronized: Init()/Set() must not run concurrently with any read (Get,
// GetUncached) - the generation atomic only invalidates per-thread Get<T>
// caches, it is not a lock guarding this container.
extern SettingsMap settingsMap;

// Executes <root>/settings/default/*.lua (sorted, required first) then the
// optional <root>/settings/*.lua overrides, scrapes bahamut.settings into
// settingsMap, applies environment overrides, and republishes the merged
// map onto the loader's own Lua state. Throws std::runtime_error when the
// default directory is missing or a settings file fails to execute. Safe to
// call again (hot reload): each call rebuilds settingsMap from scratch.
void Init(const std::filesystem::path& root = ".");

// Writes every settingsMap entry into bahamut.settings[<domain>][<KEY>] on
// the given Lua state, creating a domain table only when absent and
// otherwise mutating the existing table in place so any Lua-held reference
// to that table keeps seeing updates.
void Publish(lua_State* L);

// True when key is present in settingsMap, for callers that need to
// distinguish an absent key from one holding a falsy value.
[[nodiscard]] bool Contains(std::string_view key);

// Looks up key with no caching, converting the stored value to T:
//   held bool    -> T bool as-is; T floating 0.0/1.0; T integral 0/1; T string "true"/"false"
//   held double  -> T bool via static_cast<bool>; T floating as-is; T integral via static_cast<T>; T string formatted
//   held string  -> T bool/integral via truthiness (non-empty, != "false", != "0"); T floating 0.0/1.0 truthiness; T string as-is
// A missing key logs one error line naming the key and the T{} default returned.
template <typename T>
T GetUncached(std::string_view key)
{
    static_assert(
        std::is_same_v<T, bool> || std::is_same_v<T, std::string> || std::is_arithmetic_v<T>,
        "settings::GetUncached<T> supports bool, arithmetic types, and std::string");

    auto it = settingsMap.find(key);
    if (it == settingsMap.end())
    {
        ShowErrorFmt("settings: missing key {} (using default {})", std::string(key), T{});
        return T{};
    }

    const SettingsVariant& value = it->second;

    if constexpr (std::is_same_v<T, bool>)
    {
        return std::visit(
            [](const auto& held) -> bool
            {
                using Held = std::decay_t<decltype(held)>;
                if constexpr (std::is_same_v<Held, bool>)
                {
                    return held;
                }
                else if constexpr (std::is_same_v<Held, double>)
                {
                    return static_cast<bool>(held);
                }
                else
                {
                    return detail::StringTruthiness(held);
                }
            },
            value);
    }
    else if constexpr (std::is_same_v<T, std::string>)
    {
        return std::visit(
            [](const auto& held) -> std::string
            {
                using Held = std::decay_t<decltype(held)>;
                if constexpr (std::is_same_v<Held, bool>)
                {
                    return held ? "true" : "false";
                }
                else if constexpr (std::is_same_v<Held, double>)
                {
                    return fmt::format("{}", held);
                }
                else
                {
                    return held;
                }
            },
            value);
    }
    else
    {
        // Arithmetic (floating point or integral) beyond bool.
        return std::visit(
            [key](const auto& held) -> T
            {
                using Held = std::decay_t<decltype(held)>;
                if constexpr (std::is_same_v<Held, bool>)
                {
                    return held ? T{ 1 } : T{ 0 };
                }
                else if constexpr (std::is_same_v<Held, double>)
                {
                    if constexpr (std::is_integral_v<T>)
                    {
                        // Every settings number arrives as a Lua double, so an
                        // integral read is a narrowing conversion whose input is
                        // whatever the settings file said. NaN, an infinity, or
                        // a magnitude past T's range makes the cast undefined,
                        // so those report the key and fall back like a missing
                        // one rather than producing a garbage port or timeout.
                        const double truncated = std::trunc(held);
                        if (!std::isfinite(truncated) || !detail::TruncatedDoubleFitsIntegral<T>(truncated))
                        {
                            ShowErrorFmt(
                                "settings: key {} holds {} which is out of range for its integral type (using default {})",
                                std::string(key),
                                held,
                                T{});
                            return T{};
                        }

                        return static_cast<T>(truncated);
                    }
                    else
                    {
                        return static_cast<T>(held);
                    }
                }
                else
                {
                    return detail::StringTruthiness(held) ? T{ 1 } : T{ 0 };
                }
            },
            value);
    }
}

// Thread-local, per-key cached read: a hit whose stored generation matches
// detail::generation returns immediately; a stale hit or a miss recomputes
// via GetUncached and (re)caches. Bounded by the number of distinct keys a
// thread reads; no locking.
template <typename T>
T Get(std::string_view key)
{
    thread_local std::unordered_map<
        std::string,
        std::pair<std::uint64_t, T>,
        detail::TransparentStringHash,
        std::equal_to<>>
        cache;

    const std::uint64_t currentGeneration = detail::generation.load(std::memory_order_acquire);

    if (auto it = cache.find(key); it != cache.end())
    {
        if (it->second.first == currentGeneration)
        {
            return it->second.second;
        }

        T refreshed = GetUncached<T>(key);
        it->second  = { currentGeneration, refreshed };
        return refreshed;
    }

    T value = GetUncached<T>(key);
    cache.emplace(std::string(key), std::make_pair(currentGeneration, value));
    return value;
}

// Core/test-only mutator: overwrites (or inserts) key and bumps the
// generation counter so every thread's Get<T> cache invalidates the entry.
// Not for production Lua-driven config changes, which flow through Init().
void Set(const auto& key, const auto& value)
{
    settingsMap[std::string(key)] = SettingsVariant(value);
    detail::generation.fetch_add(1, std::memory_order_release);
}

} // namespace bahamut::settings
