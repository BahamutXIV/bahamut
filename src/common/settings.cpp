#include "settings.h"

#include "env.h"
#include "log/log.h"

#include "lua.hpp"
#include <sol/sol.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

namespace bahamut::settings
{
namespace detail
{

std::atomic<std::uint64_t> generation{ 0 };

} // namespace detail

SettingsMap settingsMap;

namespace
{
namespace fs = std::filesystem;

// Owns the private loader sol::state, opened once for the process and
// reused across every Init() call (hot reload re-execs into the same
// state, so package.loaded from an earlier run still guards a require()
// from re-running a file that never changed). defaultPackagePath is the
// state's own package.path before any settings root is prepended, so
// re-init with a different root does not accumulate stale root entries.
struct Loader
{
    sol::state  state;
    std::string defaultPackagePath;

    Loader()
    {
        state.open_libraries(
            sol::lib::base,
            sol::lib::package,
            sol::lib::string,
            sol::lib::table,
            sol::lib::math);

        sol::table package = state["package"];
        defaultPackagePath = package["path"].get_or<std::string>("");
    }
};

Loader& LoaderInstance()
{
    static Loader loader;
    return loader;
}

void ResetLoaderPackagePath(Loader& loader, const fs::path& root)
{
    sol::table  package  = loader.state["package"];
    std::string rootPath = root.generic_string();
    package["path"]      = rootPath + "/?.lua;" + loader.defaultPackagePath;
}

[[nodiscard]] std::vector<fs::path> ListLuaFilesSorted(const fs::path& directory)
{
    std::vector<fs::path> files;
    std::error_code       errorCode;
    if (!fs::is_directory(directory, errorCode))
    {
        return files;
    }

    for (const fs::directory_entry& entry : fs::directory_iterator(directory, errorCode))
    {
        if (entry.is_regular_file(errorCode) && entry.path().extension() == ".lua")
        {
            files.push_back(entry.path());
        }
    }

    std::sort(files.begin(), files.end());
    return files;
}

// Executes file exactly once, then seeds package.loaded[key] with the
// chunk's own result (or `true` when it returned nothing, matching what
// Lua's own require() would have cached) so a later require() of this
// root-relative, extension-less key sees it as already loaded and does not
// re-run the file a second time.
void ExecuteAndSeedRequireCache(sol::state& state, const fs::path& root, const fs::path& file)
{
    sol::protected_function_result scriptResult =
        state.safe_script_file(file.string(), sol::script_pass_on_error);
    if (!scriptResult.valid())
    {
        sol::error error = scriptResult;
        ShowCriticalFmt("settings: failed to execute {}: {}", file.string(), error.what());
        throw std::runtime_error(
            "settings: failed to execute " + file.string() + ": " + error.what());
    }

    std::error_code errorCode;
    fs::path        relative = fs::relative(file, root, errorCode);
    if (errorCode)
    {
        relative = file;
    }
    relative.replace_extension();
    const std::string key = relative.generic_string();

    sol::table package = state["package"];
    sol::table loaded  = package["loaded"];
    if (scriptResult.return_count() > 0)
    {
        loaded[key] = scriptResult.get<sol::object>();
    }
    else
    {
        loaded[key] = true;
    }
}

// Resets the loader state's bahamut.settings to a fresh empty table so a
// domain from a file present in an earlier Init() call cannot survive a
// call where that file no longer exists. Scoped to the private loader
// state only. Publish() onto any other Lua state is unaffected.
void ResetLoaderSettingsTable(sol::state& state)
{
    lua_State* L = state.lua_state();

    lua_getglobal(L, "bahamut");
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setglobal(L, "bahamut");
    }
    lua_newtable(L);
    lua_setfield(L, -2, "settings");
    lua_pop(L, 1); // pop bahamut
}

// Drops every package.loaded["settings/..."] entry seeded by a previous
// Init() call, so a file deleted since then cannot leave a stale
// "already loaded" hit for some later require() of its old key.
void ClearSettingsRequireCache(sol::state& state)
{
    lua_State* L = state.lua_state();

    lua_getglobal(L, "package");
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        return;
    }
    lua_getfield(L, -1, "loaded");
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 2);
        return;
    }
    const int loadedIndex = lua_gettop(L);

    std::vector<std::string> keysToClear;
    lua_pushnil(L);
    while (lua_next(L, loadedIndex) != 0)
    {
        if (lua_type(L, -2) == LUA_TSTRING)
        {
            std::string key = lua_tostring(L, -2);
            if (key.rfind("settings/", 0) == 0)
            {
                keysToClear.push_back(std::move(key));
            }
        }
        lua_pop(L, 1); // pop value, keep key for the next lua_next
    }

    for (const std::string& key : keysToClear)
    {
        lua_pushnil(L);
        lua_setfield(L, loadedIndex, key.c_str());
    }

    lua_pop(L, 2); // pop loaded, package
}

// Reads bahamut.settings with the raw Lua C API so the scrape never creates tables.
// Only bool, number and string leaves are captured.
[[nodiscard]] SettingsMap ScrapeSettingsTable(sol::state& state)
{
    SettingsMap result;
    lua_State*  L = state.lua_state();

    lua_getglobal(L, "bahamut");
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        return result;
    }

    lua_getfield(L, -1, "settings");
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 2);
        return result;
    }
    const int settingsIndex = lua_gettop(L);

    lua_pushnil(L);
    while (lua_next(L, settingsIndex) != 0)
    {
        // stack: bahamut, settings, domainKey, domainValue
        if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1))
        {
            const std::string domain           = lua_tostring(L, -2);
            const int         domainTableIndex = lua_gettop(L);

            lua_pushnil(L);
            while (lua_next(L, domainTableIndex) != 0)
            {
                // stack: ..., domainTableIndex, keyKey, keyValue
                if (lua_type(L, -2) == LUA_TSTRING)
                {
                    const std::string keyName = lua_tostring(L, -2);
                    const std::string fullKey = domain + "." + keyName;

                    switch (lua_type(L, -1))
                    {
                        case LUA_TBOOLEAN:
                            result[fullKey] = SettingsVariant(lua_toboolean(L, -1) != 0);
                            break;
                        case LUA_TNUMBER:
                            result[fullKey] =
                                SettingsVariant(static_cast<double>(lua_tonumber(L, -1)));
                            break;
                        case LUA_TSTRING:
                        {
                            std::size_t length = 0;
                            const char* text   = lua_tolstring(L, -1, &length);
                            result[fullKey]    = SettingsVariant(std::string(text, length));
                            break;
                        }
                        default:
                            break;
                    }
                }
                lua_pop(L, 1); // pop value, keep key for the next lua_next
            }
        }
        lua_pop(L, 1); // pop domainValue, keep domainKey for the next lua_next
    }

    lua_pop(L, 2); // pop settings, bahamut
    return result;
}

[[nodiscard]] std::string ToUpperAscii(std::string_view value)
{
    std::string result(value);
    std::transform(
        result.begin(),
        result.end(),
        result.begin(),
        [](unsigned char c)
        {
            return static_cast<char>(std::toupper(c));
        });
    return result;
}

[[nodiscard]] std::string TrimAscii(std::string_view value)
{
    std::size_t begin = 0;
    while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin])) != 0)
    {
        ++begin;
    }
    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0)
    {
        --end;
    }
    return std::string(value.substr(begin, end - begin));
}

// Use the merged Lua type so strings retain their bytes and published Lua
// values keep the same type as their settings file.
[[nodiscard]] SettingsVariant ParseEnvValue(
    std::string_view key, std::string_view raw, const SettingsVariant* current)
{
    // These two main keys report invalid values at their range validator.
    if (key == "main.BASE_SPEED" || key == "main.MOUNT_SPEED")
    {
        const std::string value  = TrimAscii(raw);
        double            parsed = 0.0;
        const auto        result = std::from_chars(value.data(), value.data() + value.size(), parsed);
        if (!value.empty() && result.ec == std::errc() && result.ptr == value.data() + value.size())
        {
            return parsed;
        }
        return std::string(raw);
    }
    if (current != nullptr && std::holds_alternative<std::string>(*current))
    {
        return std::string(raw);
    }

    const std::string            trimmed = TrimAscii(raw);
    double                       parsed  = 0.0;
    const char*                  first   = trimmed.data();
    const char*                  last    = trimmed.data() + trimmed.size();
    const std::from_chars_result result  = std::from_chars(first, last, parsed);
    const bool                   numeric = !trimmed.empty() && result.ec == std::errc() && result.ptr == last;

    if (current != nullptr && std::holds_alternative<bool>(*current))
    {
        return numeric ? parsed != 0.0 : detail::StringTruthiness(trimmed);
    }
    if (current != nullptr && std::holds_alternative<double>(*current) &&
        (!numeric || !std::isfinite(parsed)))
    {
        throw std::runtime_error("settings: invalid numeric environment override for " + std::string(key));
    }

    // Aliases can supply keys absent from a minimal settings tree.
    if (numeric)
    {
        return parsed;
    }
    return trimmed;
}

struct LoggingEnvAlias
{
    const char* envName;
    const char* settingsKey;
};

// Every logging key also accepts the short BAHAMUT_<KEY> form, which wins over
// the generic BAHAMUT_LOGGING_<KEY> name.
constexpr std::array<LoggingEnvAlias, 15> kLoggingEnvAliases{ {
    { "BAHAMUT_PATTERN", "logging.PATTERN" },
    { "BAHAMUT_JSON_ENABLED", "logging.JSON_ENABLED" },
    { "BAHAMUT_LOG_DEBUG", "logging.LOG_DEBUG" },
    { "BAHAMUT_LOG_INFO", "logging.LOG_INFO" },
    { "BAHAMUT_LOG_WARNING", "logging.LOG_WARNING" },
    { "BAHAMUT_DEBUG_PACKETS", "logging.DEBUG_PACKETS" },
    { "BAHAMUT_DEBUG_LUA", "logging.DEBUG_LUA" },
    { "BAHAMUT_DEBUG_EVENTS", "logging.DEBUG_EVENTS" },
    { "BAHAMUT_DEBUG_IPC", "logging.DEBUG_IPC" },
    { "BAHAMUT_DEBUG_SESSIONS", "logging.DEBUG_SESSIONS" },
    { "BAHAMUT_DEBUG_SOCKETS", "logging.DEBUG_SOCKETS" },
    { "BAHAMUT_DEBUG_SQL", "logging.DEBUG_SQL" },
    { "BAHAMUT_SQL_SLOW_QUERY_LOG_ENABLE", "logging.SQL_SLOW_QUERY_LOG_ENABLE" },
    { "BAHAMUT_SQL_SLOW_QUERY_WARNING_TIME", "logging.SQL_SLOW_QUERY_WARNING_TIME" },
    { "BAHAMUT_SQL_SLOW_QUERY_ERROR_TIME", "logging.SQL_SLOW_QUERY_ERROR_TIME" },
} };

void ApplyEnvOverrides(SettingsMap& map)
{
    std::unordered_map<std::string, std::string> overrides;
    for (const auto& [fullKey, value] : map)
    {
        const std::size_t dot = fullKey.find('.');
        if (dot == std::string::npos)
        {
            continue;
        }

        const std::string domain  = ToUpperAscii(std::string_view(fullKey).substr(0, dot));
        const std::string key     = ToUpperAscii(std::string_view(fullKey).substr(dot + 1));
        const std::string envName = "BAHAMUT_" + domain + "_" + key;
        if (std::optional<std::string> raw = bahamut::common::GetEnv(envName))
        {
            overrides[fullKey] = std::move(*raw);
        }
    }

    // Select aliases before parsing so an invalid, overridden generic value
    // cannot reject the effective configuration.
    for (const LoggingEnvAlias& alias : kLoggingEnvAliases)
    {
        if (std::optional<std::string> raw = bahamut::common::GetEnv(alias.envName))
        {
            overrides[alias.settingsKey] = std::move(*raw);
        }
    }

    for (const auto& [key, raw] : overrides)
    {
        const auto      existing = map.find(key);
        SettingsVariant value    = ParseEnvValue(key, raw, existing != map.end() ? &existing->second : nullptr);
        map[key]                 = std::move(value);
    }
}

} // namespace

void Init(const std::filesystem::path& root)
{
    Loader& loader = LoaderInstance();
    ResetLoaderPackagePath(loader, root);
    ResetLoaderSettingsTable(loader.state);
    ClearSettingsRequireCache(loader.state);

    const fs::path  defaultDir = root / "settings" / "default";
    std::error_code errorCode;
    if (!fs::is_directory(defaultDir, errorCode))
    {
        ShowErrorFmt("settings: missing default settings directory: {}", defaultDir.string());
        throw std::runtime_error(
            "settings: missing default settings directory: " + defaultDir.string());
    }

    for (const fs::path& file : ListLuaFilesSorted(defaultDir))
    {
        ExecuteAndSeedRequireCache(loader.state, root, file);
    }

    SettingsMap merged = ScrapeSettingsTable(loader.state);

    // Load optional user settings after defaults. The non-recursive scan
    // excludes settings/default/.
    const fs::path userDir = root / "settings";
    for (const fs::path& file : ListLuaFilesSorted(userDir))
    {
        ExecuteAndSeedRequireCache(loader.state, root, file);
    }

    // Rescrape and overlay rather than replace outright: a user file that
    // replaces a whole domain table (dropping keys it does not set) must
    // still leave those untouched keys at their default value.
    SettingsMap afterUserFiles = ScrapeSettingsTable(loader.state);
    for (const auto& [key, value] : afterUserFiles)
    {
        merged[key] = value;
    }

    ApplyEnvOverrides(merged);

    settingsMap = std::move(merged);
    Publish(loader.state.lua_state());

    detail::generation.fetch_add(1, std::memory_order_release);
}

void Publish(lua_State* L)
{
    sol::state_view view(L);
    lua_State*      rawState = view.lua_state();

    lua_getglobal(rawState, "bahamut");
    if (!lua_istable(rawState, -1))
    {
        lua_pop(rawState, 1);
        lua_newtable(rawState);
        lua_pushvalue(rawState, -1);
        lua_setglobal(rawState, "bahamut");
    }
    const int bahamutIndex = lua_gettop(rawState);

    lua_getfield(rawState, bahamutIndex, "settings");
    if (!lua_istable(rawState, -1))
    {
        lua_pop(rawState, 1);
        lua_newtable(rawState);
        lua_pushvalue(rawState, -1);
        lua_setfield(rawState, bahamutIndex, "settings");
    }
    const int settingsIndex = lua_gettop(rawState);

    for (const auto& [fullKey, value] : settingsMap)
    {
        const std::size_t dot = fullKey.find('.');
        if (dot == std::string::npos)
        {
            continue;
        }
        const std::string domain = fullKey.substr(0, dot);
        const std::string key    = fullKey.substr(dot + 1);

        lua_getfield(rawState, settingsIndex, domain.c_str());
        if (!lua_istable(rawState, -1))
        {
            lua_pop(rawState, 1);
            lua_newtable(rawState);
            lua_pushvalue(rawState, -1);
            lua_setfield(rawState, settingsIndex, domain.c_str());
        }
        const int domainIndex = lua_gettop(rawState);

        std::visit(
            [rawState](const auto& held)
            {
                using Held = std::decay_t<decltype(held)>;
                if constexpr (std::is_same_v<Held, bool>)
                {
                    lua_pushboolean(rawState, held ? 1 : 0);
                }
                else if constexpr (std::is_same_v<Held, double>)
                {
                    lua_pushnumber(rawState, held);
                }
                else
                {
                    lua_pushlstring(rawState, held.data(), held.size());
                }
            },
            value);
        lua_setfield(rawState, domainIndex, key.c_str());

        lua_pop(rawState, 1); // pop the domain table
    }

    // Sweep reused domain tables so keys removed during hot reload do not survive.
    lua_pushnil(rawState); // first key of settings
    while (lua_next(rawState, settingsIndex) != 0)
    {
        // stack: ... domainKey domainValue
        if (lua_type(rawState, -2) == LUA_TSTRING && lua_istable(rawState, -1))
        {
            const std::string domain           = lua_tostring(rawState, -2);
            const int         domainTableIndex = lua_gettop(rawState);

            std::vector<std::string> staleKeys;
            lua_pushnil(rawState); // first key of the domain table
            while (lua_next(rawState, domainTableIndex) != 0)
            {
                // stack: ... key value
                if (lua_type(rawState, -2) == LUA_TSTRING && !settingsMap.contains(domain + "." + lua_tostring(rawState, -2)))
                {
                    staleKeys.emplace_back(lua_tostring(rawState, -2));
                }
                lua_pop(rawState, 1); // pop value, keep key for lua_next
            }

            for (const std::string& staleKey : staleKeys)
            {
                lua_pushnil(rawState);
                lua_setfield(rawState, domainTableIndex, staleKey.c_str());
            }
        }

        lua_pop(rawState, 1); // pop domainValue, keep domainKey for lua_next
    }

    lua_pop(rawState, 2); // pop settings, bahamut
}

bool Contains(std::string_view key)
{
    return settingsMap.find(key) != settingsMap.end();
}

} // namespace bahamut::settings
