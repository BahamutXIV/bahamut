#include "lua/lua_host.h"

#include "data/enums/inv_error.h"
#include "log/log.h"
#include "lua/lua_cache.h"
#include "lua/lua_filewatcher.h"
#include "lua/lua_reloader.h"
#include "lua/name_lookup_key.h"

#include "lua.hpp"
#include <openssl/rand.h>
#include <pcg_random.hpp>
#include <sol/sol.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bahamut::lua
{
namespace
{

static_assert(sizeof(lua_Integer) == sizeof(std::uint64_t));
inline constexpr lua_Integer kLuaExactIntegerLimit = static_cast<lua_Integer>(1ULL << 53);

// Returns the lowercase cache key and the case-preserved path without ".lua",
// or nil when the path is not a safe relative script path.
int ReturnNormalizedScriptPath(lua_State* state)
{
    std::size_t               length     = 0;
    const char*               text       = luaL_checklstring(state, 1, &length);
    const LuaScriptPathResult normalized = NormalizeScriptPath(std::string_view(text, length));
    if (normalized.error != LuaScriptResolveError::None || normalized.cacheKey.empty())
    {
        lua_pushnil(state);
        return 1;
    }

    lua_pushlstring(state, normalized.cacheKey.data(), normalized.cacheKey.size());
    lua_pushlstring(state, normalized.relativePath.data(), normalized.cacheKey.size());
    return 2;
}

// Returns the shared GM name lookup key of its string argument.
int ReturnNameLookupKey(lua_State* state)
{
    std::size_t       length = 0;
    const char*       text   = luaL_checklstring(state, 1, &length);
    const std::string key    = NameLookupKey(std::string_view(text, length));
    lua_pushlstring(state, key.data(), key.size());
    return 1;
}

// Script log levels, carried as the closure upvalue of the bahamut.log functions.
enum class ScriptLogLevel : lua_Integer
{
    Debug,
    Info,
    Warn,
    Error,
};

// Writes its string argument to the service log at the level in upvalue 1.
int WriteScriptLog(lua_State* state)
{
    std::size_t       length = 0;
    const char*       text   = luaL_checklstring(state, 1, &length);
    const std::string message(text, length);
    switch (static_cast<ScriptLogLevel>(lua_tointeger(state, lua_upvalueindex(1))))
    {
        case ScriptLogLevel::Debug:
            ShowDebugFmt("{}", message);
            break;
        case ScriptLogLevel::Info:
            ShowInfoFmt("{}", message);
            break;
        case ScriptLogLevel::Warn:
            ShowWarningFmt("{}", message);
            break;
        case ScriptLogLevel::Error:
            ShowErrorFmt("{}", message);
            break;
    }
    return 0;
}

// Installs bahamut.log; the bahamut table is at the top of the stack.
void InstallScriptLog(lua_State* state)
{
    lua_newtable(state);
    lua_pushinteger(state, static_cast<lua_Integer>(ScriptLogLevel::Debug));
    lua_pushcclosure(state, WriteScriptLog, 1);
    lua_setfield(state, -2, "debug");
    lua_pushinteger(state, static_cast<lua_Integer>(ScriptLogLevel::Info));
    lua_pushcclosure(state, WriteScriptLog, 1);
    lua_setfield(state, -2, "info");
    lua_pushinteger(state, static_cast<lua_Integer>(ScriptLogLevel::Warn));
    lua_pushcclosure(state, WriteScriptLog, 1);
    lua_setfield(state, -2, "warn");
    lua_pushinteger(state, static_cast<lua_Integer>(ScriptLogLevel::Error));
    lua_pushcclosure(state, WriteScriptLog, 1);
    lua_setfield(state, -2, "error");
    lua_setfield(state, -2, "log");
}

class LuaRandomStream final
{
public:
    explicit LuaRandomStream(std::uint64_t seed)
    : generator_(seed)
    {
    }

    [[nodiscard]] double NextUnit()
    {
        // Combine 27 and 26 bits from two ordered draws for an exact 53-bit
        // fraction, then scale by 2^-53 for a portable result below one.
        const std::uint64_t high = static_cast<std::uint64_t>(NextUInt32() >> 5);
        const std::uint64_t low  = static_cast<std::uint64_t>(NextUInt32() >> 6);
        return static_cast<double>((high << 26) | low) * (1.0 / 9007199254740992.0);
    }

    [[nodiscard]] lua_Integer NextInclusive(lua_Integer lower, lua_Integer upper)
    {
        if (lower == upper)
        {
            return lower;
        }

        const std::uint64_t range         = static_cast<std::uint64_t>(upper) -
                                            static_cast<std::uint64_t>(lower) + 1;
        const bool          use32BitRange = range <= std::numeric_limits<std::uint32_t>::max();
        const std::uint64_t offset        = use32BitRange
                                                ? NextBounded32(static_cast<std::uint32_t>(range))
                                                : NextBounded64(range);
        return std::bit_cast<lua_Integer>(static_cast<std::uint64_t>(lower) + offset);
    }

    void Reseed(std::uint64_t seed)
    {
        generator_.seed(seed);
    }

private:
    [[nodiscard]] std::uint32_t NextUInt32()
    {
        return generator_();
    }

    [[nodiscard]] std::uint32_t NextBounded32(std::uint32_t bound)
    {
        const std::uint32_t threshold = (0U - bound) % bound;
        std::uint32_t       value     = 0;
        do
        {
            value = NextUInt32();
        } while (value < threshold);
        return value % bound;
    }

    [[nodiscard]] std::uint64_t NextUInt64()
    {
        const std::uint64_t high = NextUInt32();
        const std::uint64_t low  = NextUInt32();
        return (high << 32) | low;
    }

    [[nodiscard]] std::uint64_t NextBounded64(std::uint64_t bound)
    {
        const std::uint64_t threshold = (0ULL - bound) % bound;
        std::uint64_t       value     = 0;
        do
        {
            value = NextUInt64();
        } while (value < threshold);
        return value % bound;
    }

    pcg32 generator_;
};

[[nodiscard]] std::uint64_t ProductionRandomSeed()
{
    std::array<unsigned char, sizeof(std::uint64_t)> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1)
    {
        throw std::runtime_error("OpenSSL RAND_bytes failed to seed Lua random stream");
    }

    std::uint64_t seed = 0;
    for (unsigned char byte : bytes)
    {
        seed = (seed << 8) | static_cast<std::uint64_t>(byte);
    }
    return seed;
}

int ReturnLuaMathRandom(lua_State* state)
{
    auto* stream = static_cast<LuaRandomStream*>(
        lua_touserdata(state, lua_upvalueindex(1)));

    const int argumentCount = lua_gettop(state);
    if (argumentCount == 0)
    {
        lua_pushnumber(state, stream->NextUnit());
        return 1;
    }
    if (argumentCount > 2)
    {
        return luaL_error(state, "wrong number of arguments to 'random'");
    }

    const auto checkIntegerBound = [state](int index) -> lua_Integer
    {
        const lua_Number value = luaL_checknumber(state, index);
        if (!std::isfinite(value) || std::trunc(value) != value ||
            value < -static_cast<lua_Number>(kLuaExactIntegerLimit) ||
            value > static_cast<lua_Number>(kLuaExactIntegerLimit))
        {
            return static_cast<lua_Integer>(
                luaL_error(state, "integer bounds must be within [-2^53, 2^53]"));
        }
        return luaL_checkinteger(state, index);
    };

    lua_Integer lower = 1;
    lua_Integer upper = checkIntegerBound(1);
    if (argumentCount == 2)
    {
        lower = upper;
        upper = checkIntegerBound(2);
    }
    if (upper < lower)
    {
        return luaL_error(state, "interval is empty");
    }

    lua_pushinteger(state, stream->NextInclusive(lower, upper));
    return 1;
}

int ReturnLuaMathRandomFloat(lua_State* state)
{
    auto* stream = static_cast<LuaRandomStream*>(
        lua_touserdata(state, lua_upvalueindex(1)));

    if (lua_gettop(state) != 2)
    {
        return luaL_error(state, "wrong number of arguments to 'randomFloat'");
    }

    const lua_Number lower = luaL_checknumber(state, 1);
    const lua_Number upper = luaL_checknumber(state, 2);
    if (!std::isfinite(lower) || !std::isfinite(upper))
    {
        return luaL_error(state, "randomFloat bounds must be finite");
    }
    if (!(lower < upper))
    {
        return luaL_error(state, "randomFloat interval is empty");
    }

    const lua_Number result = std::lerp(lower, upper, stream->NextUnit());
    lua_pushnumber(state, result < upper ? result : std::nextafter(upper, lower));
    return 1;
}

void InstallLuaMathRandom(sol::state& state, LuaRandomStream& stream)
{
    lua_State* luaState = state.lua_state();
    lua_getglobal(luaState, "math");
    if (lua_istable(luaState, -1) == 0)
    {
        lua_pop(luaState, 1);
        luaL_error(luaState, "math table is unavailable");
        return;
    }

    lua_pushlightuserdata(luaState, &stream);
    lua_pushcclosure(luaState, ReturnLuaMathRandom, 1);
    lua_setfield(luaState, -2, "random");

    lua_pushlightuserdata(luaState, &stream);
    lua_pushcclosure(luaState, ReturnLuaMathRandomFloat, 1);
    lua_setfield(luaState, -2, "randomFloat");

    lua_pushnil(luaState);
    lua_setfield(luaState, -2, "randomseed");
    lua_pop(luaState, 1);
}

inline constexpr std::string_view kRecordedCallsField       = "__bahamutRecordedCalls";
inline constexpr std::string_view kGlobalRecordedCallsTable = "__bahamutGlobalRecordedCalls";
inline constexpr std::string_view kDynamicQuestLookupField =
    "__bahamutDynamicQuestLookup";
inline constexpr std::string_view kItemPackageItemsField              = "items";
inline constexpr std::string_view kItemPackageCountField              = "count";
inline constexpr std::string_view kItemPackageCapacityField           = "capacity";
inline constexpr std::string_view kItemPackageAccumulatesByKeyField   = "accumulatesByKey";
inline constexpr std::string_view kItemPackageAddItemFunction         = "addItem";
inline constexpr std::string_view kItemPackageAddItemsFunction        = "addItems";
inline constexpr std::string_view kItemPackageHasItemFunction         = "hasItem";
inline constexpr std::string_view kItemPackageGetItemQuantityFunction = "getItemCount";
inline constexpr std::string_view kItemPackageGetItemAtSlotFunction   = "getItemAtSlot";

class ActiveResolverSlotGuard final
{
public:
    ActiveResolverSlotGuard(
        LuaHandleRuntime&                      runtime,
        std::shared_ptr<LuaHandleResolverSlot> slot)
    : runtime_(runtime)
    , previous_(runtime.ActiveResolverSlot())
    {
        runtime_.SetActiveResolverSlot(std::move(slot));
    }

    ~ActiveResolverSlotGuard()
    {
        runtime_.SetActiveResolverSlot(std::move(previous_));
    }

    ActiveResolverSlotGuard(const ActiveResolverSlotGuard&)            = delete;
    ActiveResolverSlotGuard& operator=(const ActiveResolverSlotGuard&) = delete;

private:
    LuaHandleRuntime&                      runtime_;
    std::shared_ptr<LuaHandleResolverSlot> previous_;
};

[[nodiscard]] int AbsoluteIndex(lua_State* state, int index)
{
    if (index > 0 || index <= LUA_REGISTRYINDEX)
    {
        return index;
    }

    return lua_gettop(state) + index + 1;
}

[[nodiscard]] std::size_t RawLength(lua_State* state, int index)
{
#if LUA_VERSION_NUM >= 502
    return lua_rawlen(state, index);
#else
    return lua_objlen(state, index);
#endif
}

[[nodiscard]] std::string StackString(lua_State* state, int index)
{
    const char* value = lua_tostring(state, index);
    if (value == nullptr)
    {
        return {};
    }

    return value;
}

[[nodiscard]] bool IsLuaNumber(lua_State* state, int index)
{
    return lua_type(state, index) == LUA_TNUMBER;
}

[[nodiscard]] bool IsLuaString(lua_State* state, int index)
{
    return lua_type(state, index) == LUA_TSTRING;
}

// Script integers are exact: a fraction, NaN or infinity is not an integer.
[[nodiscard]] bool IsLuaInteger(lua_State* state, int index)
{
    if (!IsLuaNumber(state, index))
    {
        return false;
    }

    const lua_Number value = lua_tonumber(state, index);
    return std::isfinite(value) && std::trunc(value) == value;
}

// An absent or nil argument means "not given"; every other value is present.
[[nodiscard]] bool IsLuaAbsent(lua_State* state, int index)
{
    return lua_type(state, index) <= LUA_TNIL;
}

// Absent or nil passes; a present value that is not an integer raises.
void CheckOptionalIntegerArgument(lua_State* state, int index)
{
    if (!IsLuaAbsent(state, index) && !IsLuaInteger(state, index))
    {
        static_cast<void>(luaL_argerror(state, index, "integer expected"));
    }
}

// Exclusive upper bounds of the unsigned widths an integer argument narrows to.
constexpr lua_Number kUint16Bound = 65536.0;
constexpr lua_Number kUint32Bound = 4294967296.0;

[[nodiscard]] bool IsLuaIntegerInRange(lua_State* state, int index, lua_Number lower, lua_Number upperExclusive)
{
    if (!IsLuaInteger(state, index))
    {
        return false;
    }
    const lua_Number value = lua_tonumber(state, index);
    return value >= lower && value < upperExclusive;
}

// Absent or nil passes; a present value must be an integer in [lower, upperExclusive).
// The range is checked before any conversion, so an out-of-range value never wraps.
void CheckOptionalIntegerInRange(lua_State* state, int index, lua_Number lower, lua_Number upperExclusive)
{
    if (IsLuaAbsent(state, index))
    {
        return;
    }
    if (!IsLuaInteger(state, index))
    {
        static_cast<void>(luaL_argerror(state, index, "integer expected"));
    }
    const lua_Number value = lua_tonumber(state, index);
    if (value < lower || value >= upperExclusive)
    {
        static_cast<void>(luaL_argerror(state, index, "integer out of range"));
    }
}

void CheckOptionalStringArgument(lua_State* state, int index)
{
    if (!IsLuaAbsent(state, index) && !IsLuaString(state, index))
    {
        static_cast<void>(luaL_argerror(state, index, "string expected"));
    }
}

void CheckOptionalIntegerOrStringArgument(lua_State* state, int index)
{
    if (!IsLuaAbsent(state, index) && !IsLuaInteger(state, index) && !IsLuaString(state, index))
    {
        static_cast<void>(luaL_argerror(state, index, "integer or string expected"));
    }
}

void SetPackagePath(sol::state& state, const std::filesystem::path& scriptsRoot)
{
    const std::string root         = scriptsRoot.generic_string();
    sol::table        package      = state["package"];
    const std::string existingPath = package["path"].get_or<std::string>("");
    package["path"]                = root + "/?.lua;" + root + "/?;" + existingPath;
}

// Takes the script's path relative to the scripts root.
[[nodiscard]] std::string SharedModuleName(std::filesystem::path relative)
{
    if (relative.empty())
    {
        return {};
    }
    const auto family = *relative.begin();
    // The Grand Company quest builders are required by path like globals.
    const bool questBuilder = relative.generic_string().rfind("quests/grand_company/common/", 0) == 0;
    if (!questBuilder && family != "enum" && family != "utils" && family != "data" &&
        family != "combat" && family != "globals")
    {
        return {};
    }
    relative.replace_extension();
    return relative.generic_string();
}

// Returns a portable repo-relative source key for registry cleanup.
std::string ComputeRepoRelativeSource(
    const std::filesystem::path& path,
    const std::filesystem::path& scriptsRoot)
{
    std::error_code errorCode;
    // A relative scripts root has no parent; use the current directory
    // so filesystem::relative cannot silently produce an empty source key.
    const std::filesystem::path repoRoot = scriptsRoot.has_parent_path()
                                               ? scriptsRoot.parent_path()
                                               : std::filesystem::path(".");
    std::filesystem::path       relative =
        std::filesystem::relative(path, repoRoot, errorCode);
    return errorCode
               ? path.generic_string()
               : relative.generic_string();
}

// Canonical roots, resolved once; filesystem::relative would resolve them
// again for every script file.
struct ScriptRoots
{
    explicit ScriptRoots(const std::filesystem::path& scriptsRoot)
    {
        std::error_code errorCode;
        scripts      = std::filesystem::weakly_canonical(scriptsRoot, errorCode);
        scriptsValid = !errorCode;
        // Same repository root as ComputeRepoRelativeSource.
        repo = std::filesystem::weakly_canonical(
            scriptsRoot.has_parent_path() ? scriptsRoot.parent_path() : std::filesystem::path("."),
            errorCode);
        repoValid = !errorCode;
    }

    std::filesystem::path scripts;
    std::filesystem::path repo;
    bool                  scriptsValid = false;
    bool                  repoValid    = false;
};

struct ScriptSourceKeys
{
    std::string source;     // ComputeRepoRelativeSource value
    std::string moduleName; // empty outside the shared module families
};

[[nodiscard]] ScriptSourceKeys ComputeScriptSourceKeys(
    const std::filesystem::path& path,
    const ScriptRoots&           roots)
{
    std::error_code             errorCode;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, errorCode);
    const bool                  valid     = !errorCode;
    ScriptSourceKeys            keys;
    keys.source = valid && roots.repoValid
                      ? canonical.lexically_relative(roots.repo).generic_string()
                      : path.generic_string();
    if (valid && roots.scriptsValid)
    {
        keys.moduleName = SharedModuleName(canonical.lexically_relative(roots.scripts));
    }
    return keys;
}

// Stamps the active source so hot reload can remove its registry entries.
[[nodiscard]] sol::protected_function_result SafeScriptFileWithSource(
    sol::state&                  state,
    const std::filesystem::path& path,
    const ScriptSourceKeys&      keys)
{
    const std::string& source = keys.source;

    lua_State* L = state.lua_state();
    lua_getglobal(L, "bahamut");
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setglobal(L, "bahamut");
    }
    lua_getfield(L, -1, "_currentLoadingFile");
    const int previousSource = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_pushstring(L, source.c_str());
    lua_setfield(L, -2, "_currentLoadingFile");
    lua_pop(L, 1);

    sol::protected_function_result result = state.safe_script_file(
        path.string(),
        sol::script_pass_on_error);

    // Startup and explicit dependencies share one module identity. Publish a
    // new return value only after the shared file loads successfully.
    const std::string& moduleName = keys.moduleName;
    if (result.valid() && !moduleName.empty())
    {
        sol::table  loaded = state["package"]["loaded"];
        sol::object value  = result.return_count() > 0
                                 ? result.get<sol::object>()
                                 : sol::make_object(state, sol::nil);
        loaded[moduleName] = value.valid() && value != sol::nil
                                 ? value
                                 : sol::make_object(state, true);
    }

    lua_getglobal(L, "bahamut");
    if (lua_istable(L, -1))
    {
        lua_rawgeti(L, LUA_REGISTRYINDEX, previousSource);
        lua_setfield(L, -2, "_currentLoadingFile");
    }
    lua_pop(L, 1);
    luaL_unref(L, LUA_REGISTRYINDEX, previousSource);

    return result;
}

[[nodiscard]] sol::protected_function_result SafeScriptFileWithSource(
    sol::state&                  state,
    const std::filesystem::path& path,
    const ScriptRoots&           roots)
{
    return SafeScriptFileWithSource(state, path, ComputeScriptSourceKeys(path, roots));
}

void ClearFailedQuestRegistrations(
    sol::state&                  state,
    const std::filesystem::path& path,
    const std::filesystem::path& scriptsRoot)
{
    sol::object bahamutObject = state["bahamut"];
    if (!bahamutObject.is<sol::table>())
    {
        return;
    }
    sol::table        bahamut = bahamutObject.as<sol::table>();
    const std::string source  = ComputeRepoRelativeSource(path, scriptsRoot);

    const auto clearSource = [&bahamut, &source](const char* tableName)
    {
        sol::object registryObject = bahamut[tableName];
        if (!registryObject.is<sol::table>())
        {
            return;
        }
        sol::table  registry    = registryObject.as<sol::table>();
        sol::object clearObject = registry["clearFromSource"];
        if (clearObject.is<sol::protected_function>())
        {
            sol::protected_function clear = clearObject.as<sol::protected_function>();
            static_cast<void>(clear(source));
        }
    };

    clearSource("questDispatch");
    clearSource("quest");
    clearSource("director");
    clearSource("npc");
    clearSource("guildleve");
}

// Loads sorted Lua files and treats a missing directory as empty.
void LoadStartupDirectory(
    sol::state&                  state,
    const std::filesystem::path& scriptsRoot,
    const ScriptRoots&           roots,
    const std::filesystem::path& directory,
    bool                         recursive,
    std::vector<std::string>&    failedPaths)
{
    std::error_code errorCode;
    if (!std::filesystem::is_directory(directory, errorCode))
    {
        return;
    }

    std::vector<std::filesystem::path> luaFiles;
    if (recursive)
    {
        auto it = std::filesystem::recursive_directory_iterator(
            directory,
            std::filesystem::directory_options::none,
            errorCode);
        const auto end = std::filesystem::recursive_directory_iterator{};
        for (; it != end; it.increment(errorCode))
        {
            const std::filesystem::directory_entry& entry = *it;
            if (entry.is_regular_file(errorCode) && entry.path().extension() == ".lua")
            {
                luaFiles.push_back(entry.path());
            }
        }
    }
    else
    {
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::directory_iterator(directory, errorCode))
        {
            if (entry.is_regular_file(errorCode) && entry.path().extension() == ".lua")
            {
                luaFiles.push_back(entry.path());
            }
        }
    }

    std::sort(luaFiles.begin(), luaFiles.end());

    for (const std::filesystem::path& path : luaFiles)
    {
        const ScriptSourceKeys keys = ComputeScriptSourceKeys(path, roots);
        if (!keys.moduleName.empty())
        {
            sol::object loaded = state["package"]["loaded"][keys.moduleName];
            if (loaded.valid() && loaded != sol::nil &&
                (!loaded.is<bool>() || loaded.as<bool>()))
            {
                continue;
            }
        }
        sol::protected_function_result result = SafeScriptFileWithSource(
            state, path, keys);
        if (!result.valid())
        {
            ClearFailedQuestRegistrations(state, path, scriptsRoot);
            sol::error error = result;
            std::fprintf(
                stderr,
                "lua: startup script load failed for %s: %s\n",
                path.string().c_str(),
                error.what());
            failedPaths.push_back(path.string());
        }
    }
}

// Registers returned actor-template tables by class path.
void LoadActorTemplates(
    sol::state&                  state,
    const std::filesystem::path& scriptsRoot,
    const ScriptRoots&           roots,
    std::vector<std::string>&    failedPaths)
{
    constexpr std::array<std::string_view, 5> kTemplateSubdirs = {
        "populace", "object", "mapobj", "retainer", "mob"
    };

    // Minimal script roots may not initialize the actor-template registry.
    lua_State* L = state.lua_state();
    lua_getglobal(L, "bahamut");
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setglobal(L, "bahamut");
    }
    lua_getfield(L, -1, "actorTemplate");
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, -3, "actorTemplate");
    }
    lua_getfield(L, -1, "_byClassPath");
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, -3, "_byClassPath");
    }
    lua_pop(L, 3);

    for (std::string_view subdir : kTemplateSubdirs)
    {
        std::filesystem::path dir = scriptsRoot / "actor_templates" / std::string(subdir);
        std::error_code       errorCode;
        if (!std::filesystem::is_directory(dir, errorCode))
        {
            continue;
        }

        std::vector<std::filesystem::path> luaFiles;
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::recursive_directory_iterator(dir, errorCode))
        {
            if (entry.is_regular_file(errorCode) && entry.path().extension() == ".lua")
            {
                luaFiles.push_back(entry.path());
            }
        }
        std::sort(luaFiles.begin(), luaFiles.end());

        for (const std::filesystem::path& path : luaFiles)
        {
            sol::protected_function_result result = SafeScriptFileWithSource(
                state, path, roots);
            if (!result.valid())
            {
                sol::error error = result;
                std::fprintf(
                    stderr,
                    "lua: actor template load failed for %s: %s\n",
                    path.string().c_str(),
                    error.what());
                failedPaths.push_back(path.string());
                continue;
            }
            if (result.get_type() != sol::type::table)
            {
                continue;
            }

            // Match the logical keys produced by BuildActorBaseScriptPath.
            std::filesystem::path relative =
                std::filesystem::relative(path, scriptsRoot, errorCode);
            std::string cacheKey = relative.string();
            if (cacheKey.size() >= 4 && cacheKey.compare(cacheKey.size() - 4, 4, ".lua") == 0)
            {
                cacheKey.resize(cacheKey.size() - 4);
            }
            std::replace(cacheKey.begin(), cacheKey.end(), '\\', '/');

            // Raw lookup avoids sol2 creating tables on a miss.
            lua_State* nestedL = state.lua_state();
            lua_getglobal(nestedL, "bahamut");
            if (!lua_istable(nestedL, -1))
            {
                lua_pop(nestedL, 1);
                continue;
            }
            lua_getfield(nestedL, -1, "actorTemplate");
            if (!lua_istable(nestedL, -1))
            {
                lua_pop(nestedL, 2);
                continue;
            }
            lua_getfield(nestedL, -1, "_byClassPath");
            if (!lua_istable(nestedL, -1))
            {
                lua_pop(nestedL, 3);
                continue;
            }
            sol::table entity = result;
            sol::stack::push(nestedL, entity);
            lua_setfield(nestedL, -2, cacheKey.c_str());
            lua_pop(nestedL, 3);
        }
    }
}

// Loads zone defaults before returned NPC entities. The caller owns idempotency.
void LoadZoneScripts(
    sol::state&                  state,
    const std::filesystem::path& scriptsRoot,
    std::string_view             zoneName)
{
    if (zoneName.empty())
    {
        return;
    }
    const std::filesystem::path zoneRoot =
        scriptsRoot / "zones" / std::filesystem::path(zoneName);
    std::error_code errorCode;
    if (!std::filesystem::is_directory(zoneRoot, errorCode))
    {
        return;
    }

    const ScriptRoots roots(scriptsRoot);

    // Zone defaults are the only PopulaceStandard fallback registry.
    const std::filesystem::path defaultsPath = zoneRoot / "DefaultActions.lua";
    if (std::filesystem::is_regular_file(defaultsPath, errorCode))
    {
        sol::protected_function_result result = SafeScriptFileWithSource(
            state, defaultsPath, roots);
        if (!result.valid())
        {
            ClearFailedQuestRegistrations(state, defaultsPath, scriptsRoot);
            sol::error error = result;
            std::fprintf(
                stderr,
                "lua: zone defaults load failed for %s: %s\n",
                defaultsPath.string().c_str(),
                error.what());
        }
    }

    const std::filesystem::path npcsRoot = zoneRoot / "npcs";
    if (!std::filesystem::is_directory(npcsRoot, errorCode))
    {
        return;
    }

    std::vector<std::filesystem::path> luaFiles;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::recursive_directory_iterator(npcsRoot, errorCode))
    {
        if (entry.is_regular_file(errorCode) && entry.path().extension() == ".lua")
        {
            luaFiles.push_back(entry.path());
        }
    }
    std::sort(luaFiles.begin(), luaFiles.end());

    for (const std::filesystem::path& path : luaFiles)
    {
        sol::protected_function_result result = SafeScriptFileWithSource(
            state, path, roots);
        if (!result.valid())
        {
            ClearFailedQuestRegistrations(state, path, scriptsRoot);
            sol::error error = result;
            std::fprintf(
                stderr,
                "lua: npc entity load failed for %s: %s\n",
                path.string().c_str(),
                error.what());
            continue;
        }
    }
}

void LoadStartupScripts(
    sol::state&                  state,
    const std::filesystem::path& scriptsRoot,
    std::vector<std::string>&    failedPaths)
{
    // Startup and lazy-load contracts: docs/scripting/lua-runtime.md.
    const ScriptRoots roots(scriptsRoot);
    LoadStartupDirectory(state, scriptsRoot, roots, scriptsRoot / "enum", false, failedPaths);
    LoadStartupDirectory(state, scriptsRoot, roots, scriptsRoot / "utils", false, failedPaths);
    LoadStartupDirectory(state, scriptsRoot, roots, scriptsRoot / "data", false, failedPaths);
    LoadStartupDirectory(state, scriptsRoot, roots, scriptsRoot / "combat" / "basic", false, failedPaths);
    LoadStartupDirectory(state, scriptsRoot, roots, scriptsRoot / "combat", false, failedPaths);
    LoadStartupDirectory(state, scriptsRoot, roots, scriptsRoot / "globals", true, failedPaths);
    LoadActorTemplates(state, scriptsRoot, roots, failedPaths);
    LoadStartupDirectory(state, scriptsRoot, roots, scriptsRoot / "quests", true, failedPaths);
    LoadStartupDirectory(state, scriptsRoot, roots, scriptsRoot / "guildleves", true, failedPaths);
}

[[nodiscard]] std::optional<std::string> ReadScriptSource(
    const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        return std::nullopt;
    }

    std::ostringstream output;
    output << input.rdbuf();
    return output.str();
}

[[nodiscard]] std::string NormalizeLuaSource(std::string source)
{
    std::size_t offset = 0;
    while ((offset = source.find("!=", offset)) != std::string::npos)
    {
        source.replace(offset, 2, "~=");
        offset += 2;
    }

    return source;
}

void PushScalarCallbackValue(
    lua_State*              state,
    LuaCallbackArgumentType type,
    bool                    boolValue,
    double                  numberValue,
    const std::string&      stringValue)
{
    switch (type)
    {
        case LuaCallbackArgumentType::Nil:
            lua_pushnil(state);
            return;
        case LuaCallbackArgumentType::Boolean:
            lua_pushboolean(state, boolValue ? 1 : 0);
            return;
        case LuaCallbackArgumentType::Number:
            lua_pushnumber(state, numberValue);
            return;
        case LuaCallbackArgumentType::String:
            lua_pushlstring(
                state,
                stringValue.data(),
                stringValue.size());
            return;
        case LuaCallbackArgumentType::Table:
        case LuaCallbackArgumentType::ActorId:
        case LuaCallbackArgumentType::ItemRef:
        case LuaCallbackArgumentType::Handle:
            lua_pushnil(state);
            return;
    }

    lua_pushnil(state);
}

int ReturnFirstUpvalue(lua_State* state)
{
    lua_pushvalue(state, lua_upvalueindex(1));
    return 1;
}

int  RecordCallbackCall(lua_State* state);
int  RecordCallbackCallWithLeadingNumber(lua_State* state);
int  RecordGlobalCallbackCallWithLeadingNumber(lua_State* state);
int  RecordGlobalCallbackCallAndReturnActorLookupByNumberArgument(lua_State* state);
void SetNumberFunction(lua_State* state, const char* name, double value);
void PushStringNumberArgumentMap(
    lua_State*                                         state,
    const std::vector<std::pair<std::string, double>>& values);
void PushNumberArgumentSet(lua_State* state, const std::vector<std::int32_t>& values);

int ReturnBooleanForNumberArgumentSet(lua_State* state)
{
    int argumentIndex = 1;
    if (lua_istable(state, 1) != 0 && lua_gettop(state) >= 2)
    {
        argumentIndex = 2;
    }

    CheckOptionalIntegerArgument(state, argumentIndex);
    if (!IsLuaInteger(state, argumentIndex))
    {
        lua_pushboolean(state, 0);
        return 1;
    }

    const int key = static_cast<int>(lua_tointeger(state, argumentIndex));
    lua_rawgeti(state, lua_upvalueindex(1), key);
    const bool matched = lua_toboolean(state, -1) != 0;
    lua_pop(state, 1);
    lua_pushboolean(state, matched ? 1 : 0);
    return 1;
}

int ReturnNumberForNumberArgumentMap(lua_State* state)
{
    int argumentIndex = 1;
    if (lua_istable(state, 1) != 0 && lua_gettop(state) >= 2)
    {
        argumentIndex = 2;
    }

    CheckOptionalIntegerArgument(state, argumentIndex);
    if (!IsLuaInteger(state, argumentIndex))
    {
        lua_pushnumber(state, 0);
        return 1;
    }

    const int key = static_cast<int>(lua_tointeger(state, argumentIndex));
    lua_rawgeti(state, lua_upvalueindex(1), key);
    if (lua_isnumber(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnumber(state, 0);
        return 1;
    }

    const lua_Number value = lua_tonumber(state, -1);
    lua_pop(state, 1);
    lua_pushnumber(state, value);
    return 1;
}

int ReturnNumberForStringArgumentMap(lua_State* state)
{
    int argumentIndex = 1;
    if (lua_istable(state, 1) != 0 && lua_gettop(state) >= 2)
    {
        argumentIndex = 2;
    }

    CheckOptionalStringArgument(state, argumentIndex);
    if (!IsLuaString(state, argumentIndex))
    {
        lua_pushnumber(state, 0);
        return 1;
    }

    const std::string key = StackString(state, argumentIndex);
    lua_getfield(state, lua_upvalueindex(1), key.c_str());
    if (lua_isnumber(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnumber(state, 0);
        return 1;
    }

    const lua_Number value = lua_tonumber(state, -1);
    lua_pop(state, 1);
    lua_pushnumber(state, value);
    return 1;
}

int LuaFunctionArgumentIndex(lua_State* state)
{
    if (lua_istable(state, 1) != 0 && lua_gettop(state) >= 2)
    {
        return 2;
    }

    return 1;
}

void SetNilFunction(lua_State* state, const char* name);

void PushActorLookupEntry(lua_State* state, const LuaCallbackActorLookupEntry& entry)
{
    lua_newtable(state);
    lua_pushnumber(state, static_cast<lua_Number>(entry.actorId));
    lua_setfield(state, -2, "actorId");
    lua_pushlstring(state, entry.name.data(), entry.name.size());
    lua_setfield(state, -2, "actorName");
    lua_pushnumber(state, static_cast<lua_Number>(entry.actorClassId));
    lua_setfield(state, -2, "actorClassId");
    lua_pushlstring(state, entry.className.data(), entry.className.size());
    lua_setfield(state, -2, "className");
    lua_pushnumber(state, static_cast<lua_Number>(entry.hp));
    lua_setfield(state, -2, "hp");
    lua_pushnumber(state, static_cast<lua_Number>(entry.hpMax));
    lua_setfield(state, -2, "hpMax");
    lua_pushnumber(state, static_cast<lua_Number>(entry.mp));
    lua_setfield(state, -2, "mp");
    lua_pushnumber(state, static_cast<lua_Number>(entry.mpMax));
    lua_setfield(state, -2, "mpMax");
    lua_pushnumber(state, static_cast<lua_Number>(entry.tp));
    lua_setfield(state, -2, "tp");
    SetNumberFunction(state, "getID", entry.actorId);
    SetNumberFunction(state, "getActorClassId", entry.actorClassId);
    SetNumberFunction(state, "getHP", entry.hp);
    SetNumberFunction(state, "getMaxHP", entry.hpMax);
    lua_pushlstring(state, entry.name.data(), entry.name.size());
    lua_pushcclosure(state, ReturnFirstUpvalue, 1);
    lua_setfield(state, -2, "getName");
    lua_pushboolean(state, entry.isAlive ? 1 : 0);
    lua_pushcclosure(state, ReturnFirstUpvalue, 1);
    lua_setfield(state, -2, "isAlive");
    lua_pushboolean(state, entry.isAlive ? 0 : 1);
    lua_pushcclosure(state, ReturnFirstUpvalue, 1);
    lua_setfield(state, -2, "isDead");

    if (entry.hasVariableAccessors)
    {
        PushStringNumberArgumentMap(state, entry.characterVars);
        lua_pushcclosure(state, ReturnNumberForStringArgumentMap, 1);
        lua_setfield(state, -2, "getCharVar");
        PushStringNumberArgumentMap(state, entry.localVars);
        lua_pushcclosure(state, ReturnNumberForStringArgumentMap, 1);
        lua_setfield(state, -2, "getLocalVar");
    }

    if (entry.hasPosition)
    {
        lua_pushnumber(state, entry.positionX);
        lua_setfield(state, -2, "positionX");
        lua_pushnumber(state, entry.positionY);
        lua_setfield(state, -2, "positionY");
        lua_pushnumber(state, entry.positionZ);
        lua_setfield(state, -2, "positionZ");
        lua_pushnumber(state, entry.rotation);
        lua_setfield(state, -2, "rotation");

        lua_newtable(state);
        lua_pushnumber(state, entry.positionX);
        lua_rawseti(state, -2, 0);
        lua_pushnumber(state, entry.positionY);
        lua_rawseti(state, -2, 1);
        lua_pushnumber(state, entry.positionZ);
        lua_rawseti(state, -2, 2);
        lua_pushnumber(state, entry.rotation);
        lua_rawseti(state, -2, 3);
        lua_pushnumber(state, static_cast<lua_Number>(entry.zoneId));
        lua_rawseti(state, -2, 4);
        lua_pushcclosure(state, ReturnFirstUpvalue, 1);
        lua_setfield(state, -2, "getPos");

        if (!entry.privateAreaName.empty())
        {
            lua_newtable(state);
            lua_pushlstring(
                state,
                entry.privateAreaName.data(),
                entry.privateAreaName.size());
            lua_setfield(state, -2, "name");
            lua_pushnumber(state, static_cast<lua_Number>(entry.privateAreaType));
            lua_setfield(state, -2, "type");
            lua_pushcclosure(state, ReturnFirstUpvalue, 1);
            lua_setfield(state, -2, "getPrivateArea");
        }
        else
        {
            SetNilFunction(state, "getPrivateArea");
        }
    }

    for (const std::string& functionName : entry.globalCallFunctionNamesWithActorId)
    {
        lua_pushvalue(state, -1);
        lua_pushnumber(state, static_cast<lua_Number>(entry.actorId));
        lua_pushlstring(state, functionName.data(), functionName.size());
        lua_pushcclosure(state, RecordGlobalCallbackCallWithLeadingNumber, 3);
        lua_setfield(state, -2, functionName.c_str());
    }
}

void SetNumberFunction(lua_State* state, const char* name, double value)
{
    lua_pushnumber(state, static_cast<lua_Number>(value));
    lua_pushcclosure(state, ReturnFirstUpvalue, 1);
    lua_setfield(state, -2, name);
}

void SetBooleanForBitFlagFunction(
    lua_State*    state,
    const char*   name,
    std::uint32_t flags)
{
    lua_newtable(state);
    constexpr std::uint32_t kFlagBitCount = std::numeric_limits<decltype(flags)>::digits;
    for (std::uint32_t bitIndex = 0; bitIndex < kFlagBitCount; ++bitIndex)
    {
        if ((flags & (1U << bitIndex)) == 0)
        {
            continue;
        }

        lua_pushboolean(state, 1);
        lua_rawseti(state, -2, static_cast<lua_Integer>(bitIndex));
    }

    lua_pushcclosure(state, ReturnBooleanForNumberArgumentSet, 1);
    lua_setfield(state, -2, name);
}

void SetNumberMapFunction(
    lua_State*                          state,
    const char*                         name,
    const std::array<std::uint16_t, 4>& values)
{
    lua_newtable(state);
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        lua_pushinteger(state, static_cast<lua_Integer>(values[index]));
        lua_rawseti(state, -2, static_cast<int>(index));
    }

    lua_pushcclosure(state, ReturnNumberForNumberArgumentMap, 1);
    lua_setfield(state, -2, name);
}

void SetNilFunction(lua_State* state, const char* name)
{
    lua_pushnil(state);
    lua_pushcclosure(state, ReturnFirstUpvalue, 1);
    lua_setfield(state, -2, name);
}

// Player variable scratch provides same-hook read-after-write visibility.
// Zero values are represented by missing keys.
enum class VarScratchOp
{
    SetValue       = 0,
    IncrementValue = 1,
    SetExpiration  = 2,
    ClearPrefix    = 3,
    SetLocalValue  = 4
};

[[nodiscard]] lua_Number ReadVarScratchValue(
    lua_State*         state,
    int                scratchIndex,
    const std::string& name)
{
    lua_getfield(state, scratchIndex, name.c_str());
    const lua_Number value = lua_isnumber(state, -1) != 0 ? lua_tonumber(state, -1) : 0.0;
    lua_pop(state, 1);
    return value;
}

void WriteVarScratchValue(
    lua_State*         state,
    int                scratchIndex,
    const std::string& name,
    lua_Number         value)
{
    if (value == 0.0)
    {
        lua_pushnil(state);
    }
    else
    {
        lua_pushnumber(state, value);
    }
    lua_setfield(state, scratchIndex, name.c_str());
}

// Lua permits removing the current field during lua_next traversal.
void RemoveVarScratchPrefix(
    lua_State*         state,
    int                scratchIndex,
    const std::string& prefix)
{
    const int absScratch = AbsoluteIndex(state, scratchIndex);
    lua_pushnil(state);
    while (lua_next(state, absScratch) != 0)
    {
        const bool        isStringKey = lua_type(state, -2) == LUA_TSTRING;
        const std::string key         = isStringKey ? StackString(state, -2) : std::string();
        lua_pop(state, 1); // pop value; key stays on top for the next lua_next call
        if (isStringKey && key.starts_with(prefix))
        {
            lua_pushnil(state);
            lua_setfield(state, absScratch, key.c_str());
        }
    }
}

int ReturnVarScratchValue(lua_State* state)
{
    const int argumentIndex = LuaFunctionArgumentIndex(state);
    CheckOptionalStringArgument(state, argumentIndex);
    if (!IsLuaString(state, argumentIndex))
    {
        lua_pushnumber(state, 0);
        return 1;
    }

    const std::string name = StackString(state, argumentIndex);
    lua_pushnumber(state, ReadVarScratchValue(state, lua_upvalueindex(1), name));
    return 1;
}

int RecordVarScratchMutation(lua_State* state)
{
    // Record the saved call before updating scratch.
    static_cast<void>(RecordCallbackCall(state));

    const int          argumentIndex = LuaFunctionArgumentIndex(state);
    const int          scratch       = lua_upvalueindex(2);
    const VarScratchOp op =
        static_cast<VarScratchOp>(lua_tointeger(state, lua_upvalueindex(3)));

    switch (op)
    {
        // Scratch only takes what the action decoder accepts (a character variable is a
        // 32-bit signed value with an optional expiry, a local variable an unsigned one),
        // so a dropped write is never visible to later reads.
        case VarScratchOp::SetValue:
        case VarScratchOp::SetLocalValue:
        {
            const bool local = op == VarScratchOp::SetLocalValue;
            const bool valueOk =
                local ? IsLuaIntegerInRange(state, argumentIndex + 1, 0, kUint32Bound)
                      : IsLuaIntegerInRange(state, argumentIndex + 1, -2147483648.0, 2147483648.0);
            const bool expiryOk = local || IsLuaAbsent(state, argumentIndex + 2) ||
                                  IsLuaIntegerInRange(state, argumentIndex + 2, 0, kUint32Bound);
            if (IsLuaString(state, argumentIndex) && valueOk && expiryOk)
            {
                WriteVarScratchValue(
                    state,
                    scratch,
                    StackString(state, argumentIndex),
                    lua_tonumber(state, argumentIndex + 1));
            }
            return 0;
        }
        case VarScratchOp::IncrementValue:
        {
            // A wrong-typed delta leaves the scratch alone; the decoder rejects the action.
            if (IsLuaString(state, argumentIndex) &&
                (IsLuaIntegerInRange(state, argumentIndex + 1, -2147483648.0, 2147483648.0) ||
                 IsLuaAbsent(state, argumentIndex + 1)))
            {
                const std::string name  = StackString(state, argumentIndex);
                const lua_Number  delta = IsLuaAbsent(state, argumentIndex + 1)
                                              ? 1.0
                                              : lua_tonumber(state, argumentIndex + 1);
                WriteVarScratchValue(
                    state,
                    scratch,
                    name,
                    ReadVarScratchValue(state, scratch, name) + delta);
            }
            return 0;
        }
        case VarScratchOp::SetExpiration:
            // Expiration changes do not affect the pending value.
            return 0;
        case VarScratchOp::ClearPrefix:
        {
            if (IsLuaString(state, argumentIndex))
            {
                RemoveVarScratchPrefix(state, scratch, StackString(state, argumentIndex));
            }
            return 0;
        }
    }
    return 0;
}

// Installs player variable accessors over the seeded scratch tables.
void InstallVarAccessors(
    lua_State*                                         state,
    int                                                ownerIndex,
    const std::vector<std::pair<std::string, double>>& characterVars,
    const std::vector<std::pair<std::string, double>>& localVars)
{
    const int owner = AbsoluteIndex(state, ownerIndex);

    PushStringNumberArgumentMap(state, characterVars);
    const int characterScratch = AbsoluteIndex(state, -1);
    PushStringNumberArgumentMap(state, localVars);
    const int localScratch = AbsoluteIndex(state, -1);

    lua_pushvalue(state, characterScratch);
    lua_pushcclosure(state, ReturnVarScratchValue, 1);
    lua_setfield(state, owner, "getCharVar");

    lua_pushvalue(state, localScratch);
    lua_pushcclosure(state, ReturnVarScratchValue, 1);
    lua_setfield(state, owner, "getLocalVar");

    struct VarScratchMutator
    {
        const char*  name;
        int          scratchIndex;
        VarScratchOp op;
    };

    const std::array<VarScratchMutator, 5> mutators = { {
        { "setCharVar", characterScratch, VarScratchOp::SetValue },
        { "incrementCharVar", characterScratch, VarScratchOp::IncrementValue },
        { "setCharVarExpiration", characterScratch, VarScratchOp::SetExpiration },
        { "clearVarsWithPrefix", characterScratch, VarScratchOp::ClearPrefix },
        { "setLocalVar", localScratch, VarScratchOp::SetLocalValue },
    } };
    for (const VarScratchMutator& mutator : mutators)
    {
        lua_pushstring(state, mutator.name);
        lua_pushvalue(state, mutator.scratchIndex);
        lua_pushinteger(state, static_cast<lua_Integer>(mutator.op));
        lua_pushcclosure(state, RecordVarScratchMutation, 3);
        lua_setfield(state, owner, mutator.name);
    }

    lua_pop(state, 2);
}

// Installs the completed quest accessor over the seeded scratch table.
void InstallCompletedQuestAccessors(
    lua_State*                       state,
    int                              ownerIndex,
    const std::vector<std::int32_t>& completedQuestIds)
{
    const int owner = AbsoluteIndex(state, ownerIndex);

    PushNumberArgumentSet(state, completedQuestIds);
    const int scratch = AbsoluteIndex(state, -1);

    lua_pushvalue(state, scratch);
    lua_pushcclosure(state, ReturnBooleanForNumberArgumentSet, 1);
    lua_setfield(state, owner, "hasCompletedQuest");

    lua_pop(state, 1);
}

void PushQuestLookupEntry(lua_State* state, const LuaCallbackQuestLookupEntry& entry)
{
    lua_newtable(state);
    lua_pushnumber(state, static_cast<lua_Number>(entry.actorId));
    lua_setfield(state, -2, "actorId");
    lua_pushlstring(state, entry.name.data(), entry.name.size());
    lua_setfield(state, -2, "actorName");
    lua_pushnumber(state, static_cast<lua_Number>(entry.questId));
    lua_setfield(state, -2, "questId");
    lua_pushnumber(state, static_cast<lua_Number>(entry.currentPhase));
    lua_setfield(state, -2, "currentPhase");
    lua_pushnumber(state, static_cast<lua_Number>(entry.questFlags));
    lua_setfield(state, -2, "questFlags");

    SetNumberFunction(state, "getQuestId", entry.questId);
    SetNumberFunction(state, "getPhase", entry.currentPhase);
    SetBooleanForBitFlagFunction(state, "getQuestFlag", entry.questFlags);
    SetNumberMapFunction(state, "getCounter", entry.counters);
    SetNumberFunction(state, "getNpcLsFrom", entry.npcLsFrom);
    SetNumberFunction(state, "getNpcLsMsgStep", entry.npcLsMsgStep);
    SetNilFunction(state, "clearQuestData");
    SetNilFunction(state, "clearQuestFlags");
    SetNilFunction(state, "saveData");

    for (const std::string& functionName : entry.globalCallFunctionNamesWithActorId)
    {
        lua_pushvalue(state, -1);
        lua_pushnumber(state, static_cast<lua_Number>(entry.actorId));
        lua_pushlstring(state, functionName.data(), functionName.size());
        lua_pushcclosure(state, RecordGlobalCallbackCallWithLeadingNumber, 3);
        lua_setfield(state, -2, functionName.c_str());
    }

    // GetQuest remains a frozen per-hook snapshot to preserve sequence timing.
}

void PushStatusEffectLookupEntry(
    lua_State*                                state,
    const LuaCallbackStatusEffectLookupEntry& entry)
{
    lua_newtable(state);
    lua_pushnumber(state, static_cast<lua_Number>(entry.statusEffectId));
    lua_setfield(state, -2, "statusEffectId");
    lua_pushnumber(state, static_cast<lua_Number>(entry.statusId));
    lua_setfield(state, -2, "statusId");
    lua_pushnumber(state, static_cast<lua_Number>(entry.duration));
    lua_setfield(state, -2, "duration");
    lua_pushnumber(state, static_cast<lua_Number>(entry.magnitude));
    lua_setfield(state, -2, "magnitude");
    lua_pushnumber(state, static_cast<lua_Number>(entry.tick));
    lua_setfield(state, -2, "tick");
    lua_pushnumber(state, static_cast<lua_Number>(entry.tier));
    lua_setfield(state, -2, "tier");
    lua_pushnumber(state, static_cast<lua_Number>(entry.extra));
    lua_setfield(state, -2, "extra");

    SetNumberFunction(state, "getStatusEffectId", entry.statusEffectId);
    SetNumberFunction(state, "getStatusId", entry.statusId);
    SetNumberFunction(state, "getDuration", entry.duration);
    SetNumberFunction(state, "getTickMs", entry.tick);
    SetNumberFunction(state, "getMagnitude", static_cast<double>(entry.magnitude));
    SetNumberFunction(state, "getTier", entry.tier);
    SetNumberFunction(state, "getExtra", static_cast<double>(entry.extra));
    SetNilFunction(state, "setDuration");
    SetNilFunction(state, "setExtra");
    SetNilFunction(state, "setMagnitude");
    SetNilFunction(state, "setTier");
}

void PushItemEntry(lua_State* state, const LuaCallbackItemEntry& entry)
{
    lua_newtable(state);
    lua_pushnumber(state, static_cast<lua_Number>(entry.itemId));
    lua_setfield(state, -2, "itemId");
    lua_pushlstring(state, entry.name.data(), entry.name.size());
    lua_setfield(state, -2, "name");
    lua_pushlstring(state, entry.category.data(), entry.category.size());
    lua_setfield(state, -2, "category");
    lua_pushnumber(state, static_cast<lua_Number>(entry.maxStack));
    lua_setfield(state, -2, "maxStack");
    lua_pushnumber(state, static_cast<lua_Number>(entry.sellPrice));
    lua_setfield(state, -2, "sellPrice");
    lua_pushboolean(state, entry.isRare ? 1 : 0);
    lua_setfield(state, -2, "isRare");
    lua_pushboolean(state, entry.isExclusive ? 1 : 0);
    lua_setfield(state, -2, "isExclusive");
    lua_pushnumber(state, static_cast<lua_Number>(entry.mainSkill));
    lua_setfield(state, -2, "mainSkill");
    lua_pushnumber(state, static_cast<lua_Number>(entry.durability));
    lua_setfield(state, -2, "durability");
    lua_pushnumber(state, static_cast<lua_Number>(entry.equipmentLevel));
    lua_setfield(state, -2, "equipmentLevel");
    lua_pushboolean(state, entry.isRepairable ? 1 : 0);
    lua_setfield(state, -2, "isRepairable");
    lua_pushnumber(state, static_cast<lua_Number>(entry.npcRepairPrice));
    lua_setfield(state, -2, "npcRepairPrice");
    lua_pushnumber(state, static_cast<lua_Number>(entry.repairItem));
    lua_setfield(state, -2, "repairItem");
    lua_pushnumber(state, static_cast<lua_Number>(entry.repairItemQuantity));
    lua_setfield(state, -2, "repairItemQuantity");
    lua_pushnumber(state, static_cast<lua_Number>(entry.repairSkill));
    lua_setfield(state, -2, "repairSkill");
    lua_pushnumber(state, static_cast<lua_Number>(entry.repairLevel));
    lua_setfield(state, -2, "repairLevel");
}

void PushGuildleveEntry(lua_State* state, const LuaCallbackGuildleveEntry& entry)
{
    lua_newtable(state);
    lua_pushnumber(state, static_cast<lua_Number>(entry.guildleveId));
    lua_setfield(state, -2, "guildleveId");
    lua_pushnumber(state, static_cast<lua_Number>(entry.classType));
    lua_setfield(state, -2, "classType");
    lua_pushnumber(state, static_cast<lua_Number>(entry.location));
    lua_setfield(state, -2, "location");
    lua_pushnumber(state, static_cast<lua_Number>(entry.level));
    lua_setfield(state, -2, "level");
    lua_pushnumber(state, static_cast<lua_Number>(entry.aetheryte));
    lua_setfield(state, -2, "aetheryte");
    lua_pushnumber(state, static_cast<lua_Number>(entry.plateId));
    lua_setfield(state, -2, "plateId");
    lua_pushnumber(state, static_cast<lua_Number>(entry.borderId));
    lua_setfield(state, -2, "borderId");
    lua_pushnumber(state, static_cast<lua_Number>(entry.objective));
    lua_setfield(state, -2, "objective");
    lua_pushnumber(state, static_cast<lua_Number>(entry.partyRecommended));
    lua_setfield(state, -2, "partyRecommended");
    lua_pushnumber(state, static_cast<lua_Number>(entry.targetLocation));
    lua_setfield(state, -2, "targetLocation");
    lua_pushnumber(state, static_cast<lua_Number>(entry.markerZoneId));
    lua_setfield(state, -2, "markerZoneId");
    lua_pushnumber(state, static_cast<lua_Number>(entry.authority));
    lua_setfield(state, -2, "authority");
    lua_pushnumber(state, static_cast<lua_Number>(entry.timeLimit));
    lua_setfield(state, -2, "timeLimit");
    lua_pushnumber(state, static_cast<lua_Number>(entry.skill));
    lua_setfield(state, -2, "skill");
    lua_pushnumber(state, static_cast<lua_Number>(entry.favorCount));
    lua_setfield(state, -2, "favorCount");
    lua_pushnumber(state, static_cast<lua_Number>(entry.aim1));
    lua_setfield(state, -2, "aim1");
    lua_pushnumber(state, static_cast<lua_Number>(entry.aim2));
    lua_setfield(state, -2, "aim2");
    lua_pushnumber(state, static_cast<lua_Number>(entry.aim3));
    lua_setfield(state, -2, "aim3");
    lua_pushnumber(state, static_cast<lua_Number>(entry.aim4));
    lua_setfield(state, -2, "aim4");
    lua_pushnumber(state, static_cast<lua_Number>(entry.item1));
    lua_setfield(state, -2, "item1");
    lua_pushnumber(state, static_cast<lua_Number>(entry.item2));
    lua_setfield(state, -2, "item2");
    lua_pushnumber(state, static_cast<lua_Number>(entry.item3));
    lua_setfield(state, -2, "item3");
    lua_pushnumber(state, static_cast<lua_Number>(entry.item4));
    lua_setfield(state, -2, "item4");
    lua_pushnumber(state, static_cast<lua_Number>(entry.mob1));
    lua_setfield(state, -2, "mob1");
    lua_pushnumber(state, static_cast<lua_Number>(entry.mob2));
    lua_setfield(state, -2, "mob2");
    lua_pushnumber(state, static_cast<lua_Number>(entry.mob3));
    lua_setfield(state, -2, "mob3");
    lua_pushnumber(state, static_cast<lua_Number>(entry.mob4));
    lua_setfield(state, -2, "mob4");
    if (!entry.gatheringSources.empty())
    {
        lua_newtable(state);
        int index = 1;
        for (const auto& source : entry.gatheringSources)
        {
            lua_newtable(state);
            for (const auto& [name, value] : std::array<std::pair<const char*, double>, 8>{ { { "catalogPointId", source.catalogPointId }, { "actorClassId", source.actorClassId }, { "aimSlot", source.aimSlot }, { "x", source.x }, { "y", source.y }, { "z", source.z }, { "radius", source.radius }, { "sourceIndex", static_cast<double>(index) } } })
            {
                lua_pushnumber(state, value);
                lua_setfield(state, -2, name);
            }
            lua_newtable(state);
            for (int difficulty = 0; difficulty < 5; ++difficulty)
            {
                lua_pushnumber(state, source.gradeByDifficulty[difficulty]);
                lua_rawseti(state, -2, difficulty + 1);
            }
            lua_setfield(state, -2, "gradeByDifficulty");
            lua_rawseti(state, -2, index++);
        }
        lua_setfield(state, -2, "gatheringSources");
    }
    const auto pushRoster = [&](const char* field, const std::vector<std::uint32_t>& rosterIds)
    {
        if (rosterIds.empty())
        {
            return;
        }
        lua_newtable(state);
        int index = 1;
        for (const std::uint32_t id : rosterIds)
        {
            lua_pushnumber(state, static_cast<lua_Number>(id));
            lua_rawseti(state, -2, index++);
        }
        lua_setfield(state, -2, field);
    };
    pushRoster("markerIds", entry.markerIds);
    pushRoster("spawnIds", entry.spawnIds);
    const auto pushIds = [&](const std::vector<std::uint32_t>& ids)
    {
        lua_newtable(state);
        int index = 1;
        for (const std::uint32_t id : ids)
        {
            lua_pushnumber(state, static_cast<lua_Number>(id));
            lua_rawseti(state, -2, index++);
        }
    };
    if (entry.aimIncludesEarlier)
    {
        lua_pushboolean(state, 1);
        lua_setfield(state, -2, "aimIncludesEarlier");
    }
    if (!entry.stages.empty())
    {
        lua_newtable(state);
        int index = 1;
        for (const auto& stage : entry.stages)
        {
            pushIds(stage);
            lua_rawseti(state, -2, index++);
        }
        lua_setfield(state, -2, "stages");
    }
    const auto pushRunner = [&](const LuaCallbackGuildleveRunner& runner)
    {
        lua_newtable(state);
        for (const auto& [name, value] : std::array<std::pair<const char*, double>, 5>{ { { "battleNpcId", runner.battleNpcId }, { "fleeAt", runner.fleeAt }, { "speedMultiplier", runner.speedMultiplier }, { "stage", static_cast<double>(runner.stage) + 1 }, { "marker", static_cast<double>(runner.marker) + 1 } } })
        {
            lua_pushnumber(state, value);
            lua_setfield(state, -2, name);
        }
        if (runner.hpAtMost != 0)
        {
            lua_pushnumber(state, runner.hpAtMost);
            lua_setfield(state, -2, "hpAtMost");
        }
        lua_newtable(state);
        int point = 1;
        for (const auto& step : runner.path)
        {
            lua_newtable(state);
            for (int axis = 0; axis < 3; ++axis)
            {
                lua_pushnumber(state, step[axis]);
                lua_setfield(state, -2, axis == 0 ? "x" : (axis == 1 ? "y" : "z"));
            }
            lua_rawseti(state, -2, point++);
        }
        lua_setfield(state, -2, "path");
    };
    if (entry.runner)
    {
        pushRunner(*entry.runner);
        lua_setfield(state, -2, "runner");
    }
    if (!entry.runners.empty())
    {
        lua_newtable(state);
        int index = 1;
        for (const auto& runner : entry.runners)
        {
            pushRunner(runner);
            lua_rawseti(state, -2, index++);
        }
        lua_setfield(state, -2, "runners");
    }
    if (!entry.stageMarkers.empty())
    {
        lua_newtable(state);
        int index = 1;
        for (const auto marker : entry.stageMarkers)
        {
            lua_pushnumber(state, static_cast<double>(marker) + 1);
            lua_rawseti(state, -2, index++);
        }
        lua_setfield(state, -2, "stageMarkers");
    }
    if (!entry.adds.empty())
    {
        static constexpr std::array<const char*, 5> kTriggers{ "health", "kills", "aims", "aim", "point" };
        lua_newtable(state);
        int index = 1;
        for (const auto& add : entry.adds)
        {
            lua_newtable(state);
            pushIds(add.ids);
            lua_setfield(state, -2, "ids");
            pushIds(add.repeatIds);
            lua_setfield(state, -2, "repeatIds");
            pushIds(add.countIds);
            lua_setfield(state, -2, "countIds");
            lua_pushstring(state, kTriggers[add.trigger < kTriggers.size() ? add.trigger : 0]);
            lua_setfield(state, -2, "on");
            for (const auto& [name, value] : std::array<std::pair<const char*, double>, 5>{ { { "watch", static_cast<double>(add.watch) }, { "hpAtMost", static_cast<double>(add.hpAtMost) }, { "aim", static_cast<double>(add.aimSlot) + 1 }, { "atLeast", static_cast<double>(add.atLeast) }, { "cooldown", static_cast<double>(add.cooldown) } } })
            {
                lua_pushnumber(state, value);
                lua_setfield(state, -2, name);
            }
            lua_pushboolean(state, add.onDeath ? 1 : 0);
            lua_setfield(state, -2, "onDeath");
            lua_pushboolean(state, add.holdsCompletion ? 1 : 0);
            lua_setfield(state, -2, "holdCompletion");
            lua_pushnumber(state, static_cast<double>(add.point) + 1);
            lua_setfield(state, -2, "point");
            if (add.creditAim != 255)
            {
                lua_pushnumber(state, static_cast<double>(add.creditAim) + 1);
                lua_setfield(state, -2, "creditAim");
            }
            lua_rawseti(state, -2, index++);
        }
        lua_setfield(state, -2, "adds");
    }
    const auto pushPosition = [&](const std::array<double, 3>& position)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            lua_pushnumber(state, position[axis]);
            lua_setfield(state, -2, axis == 0 ? "x" : (axis == 1 ? "y" : "z"));
        }
    };
    if (!entry.points.empty())
    {
        lua_newtable(state);
        int index = 1;
        for (const auto& point : entry.points)
        {
            lua_newtable(state);
            pushPosition(point.position);
            lua_pushstring(state, point.proximity ? "proximity" : "examine");
            lua_setfield(state, -2, "trigger");
            lua_pushnumber(state, point.radius);
            lua_setfield(state, -2, "radius");
            lua_pushnumber(state, point.chance);
            lua_setfield(state, -2, "chance");
            if (point.credit < 4)
            {
                lua_pushnumber(state, static_cast<double>(point.credit) + 1);
                lua_setfield(state, -2, "credit");
            }
            if (point.after != 255)
            {
                lua_pushnumber(state, static_cast<double>(point.after) + 1);
                lua_setfield(state, -2, "after");
            }
            pushIds(point.ids);
            lua_setfield(state, -2, "ids");
            pushIds(point.trapIds);
            lua_setfield(state, -2, "trapIds");
            for (const auto& [name, value] : std::array<std::pair<const char*, bool>, 2>{ { { "needsSupply", point.needsSupply }, { "protect", point.protect } } })
            {
                lua_pushboolean(state, value ? 1 : 0);
                lua_setfield(state, -2, name);
            }
            lua_rawseti(state, -2, index++);
        }
        lua_setfield(state, -2, "points");
    }
    if (entry.supply)
    {
        lua_newtable(state);
        pushIds(entry.supply->ids);
        lua_setfield(state, -2, "ids");
        lua_pushnumber(state, entry.supply->maximum);
        lua_setfield(state, -2, "maximum");
        if (entry.supply->command != 0)
        {
            lua_pushnumber(state, static_cast<double>(entry.supply->command));
            lua_setfield(state, -2, "command");
        }
        lua_setfield(state, -2, "supply");
    }
    if (entry.survive)
    {
        lua_newtable(state);
        lua_pushnumber(state, entry.survive->seconds);
        lua_setfield(state, -2, "seconds");
        lua_pushnumber(state, entry.survive->radius);
        lua_setfield(state, -2, "radius");
        pushPosition(entry.survive->position);
        lua_newtable(state);
        int index = 1;
        for (const auto& wave : entry.survive->waves)
        {
            lua_newtable(state);
            lua_pushnumber(state, wave.at);
            lua_setfield(state, -2, "at");
            lua_newtable(state);
            int choice = 1;
            for (const auto& ids : wave.choices)
            {
                pushIds(ids);
                lua_rawseti(state, -2, choice++);
            }
            lua_setfield(state, -2, "choices");
            lua_rawseti(state, -2, index++);
        }
        lua_setfield(state, -2, "waves");
        pushIds(entry.survive->finalIds);
        lua_setfield(state, -2, "final");
        lua_setfield(state, -2, "survive");
    }
    if (!entry.allies.empty())
    {
        lua_newtable(state);
        int index = 1;
        for (const auto& ally : entry.allies)
        {
            lua_newtable(state);
            lua_pushnumber(state, static_cast<double>(ally.battleNpcId));
            lua_setfield(state, -2, "battleNpcId");
            lua_pushboolean(state, ally.failOnDeath ? 1 : 0);
            lua_setfield(state, -2, "failOnDeath");
            if (ally.aimSlot < 4)
            {
                lua_pushnumber(state, static_cast<double>(ally.aimSlot) + 1);
                lua_setfield(state, -2, "aim");
                pushIds(ally.creditAfter);
                lua_setfield(state, -2, "creditAfter");
            }
            lua_rawseti(state, -2, index++);
        }
        lua_setfield(state, -2, "allies");
    }
    if (!entry.revealPairs.empty())
    {
        lua_newtable(state);
        lua_pushnumber(state, entry.realPairs);
        lua_setfield(state, -2, "realPairs");
        lua_newtable(state);
        int index = 1;
        for (const auto& pair : entry.revealPairs)
        {
            lua_newtable(state);
            pushIds(pair.decoys);
            lua_setfield(state, -2, "decoys");
            pushIds(pair.revealed);
            lua_setfield(state, -2, "revealed");
            lua_rawseti(state, -2, index++);
        }
        lua_setfield(state, -2, "pairs");
        lua_setfield(state, -2, "reveal");
    }
    if (!entry.drops.empty())
    {
        lua_newtable(state);
        int index = 1;
        for (const auto& drop : entry.drops)
        {
            lua_newtable(state);
            for (const auto& [name, value] : std::array<std::pair<const char*, double>, 4>{ { { "aim", static_cast<double>(drop.aimSlot) + 1 }, { "chance", drop.chancePercent }, { "min", drop.minimum }, { "max", drop.maximum } } })
            {
                lua_pushnumber(state, value);
                lua_setfield(state, -2, name);
            }
            lua_rawseti(state, -2, index++);
        }
        lua_setfield(state, -2, "drops");
    }
    if (entry.factionId != 0)
    {
        for (const auto& [name, value] : std::array<std::pair<const char*, double>, 3>{ { { "factionId", static_cast<double>(entry.factionId) }, { "factionCreditReward", static_cast<double>(entry.factionCreditReward) }, { "factionCreditCost", static_cast<double>(entry.factionCreditCost) } } })
        {
            lua_pushnumber(state, value);
            lua_setfield(state, -2, name);
        }
    }
    for (const auto& [name, value] : std::array<std::pair<const char*, double>, 5>{ { { "levequestGil", static_cast<double>(entry.levequestGil) }, { "rewardItem1", static_cast<double>(entry.rewardItem1) }, { "rewardQuantity1", static_cast<double>(entry.rewardQuantity1) }, { "rewardItem2", static_cast<double>(entry.rewardItem2) }, { "rewardQuantity2", static_cast<double>(entry.rewardQuantity2) } } })
    {
        lua_pushnumber(state, value);
        lua_setfield(state, -2, name);
    }
    lua_pushboolean(state, entry.fixedDifficulty ? 1 : 0);
    lua_setfield(state, -2, "fixedDifficulty");
    lua_pushboolean(state, entry.heldBack ? 1 : 0);
    lua_setfield(state, -2, "heldBack");
}

void PushItemPackageLookupItem(
    lua_State*                              state,
    const LuaCallbackItemPackageLookupItem& item)
{
    lua_newtable(state);
    lua_pushnumber(state, static_cast<lua_Number>(item.itemId));
    lua_setfield(state, -2, "itemId");
    lua_pushnumber(state, static_cast<lua_Number>(item.quantity));
    lua_setfield(state, -2, "quantity");
    lua_pushnumber(state, static_cast<lua_Number>(item.quality));
    lua_setfield(state, -2, "quality");
    lua_pushnumber(state, static_cast<lua_Number>(item.durability));
    lua_setfield(state, -2, "durability");
}

void PushItemPackageLookupEntry(
    lua_State*                               state,
    const LuaCallbackItemPackageLookupEntry& entry)
{
    lua_newtable(state);
    lua_pushnumber(state, static_cast<lua_Number>(entry.packageId));
    lua_setfield(state, -2, "packageId");
    lua_pushnumber(state, static_cast<lua_Number>(entry.capacity));
    lua_setfield(state, -2, kItemPackageCapacityField.data());
    lua_pushnumber(state, static_cast<lua_Number>(entry.items.size()));
    lua_setfield(state, -2, kItemPackageCountField.data());
    lua_pushboolean(state, entry.accumulatesByKey ? 1 : 0);
    lua_setfield(state, -2, kItemPackageAccumulatesByKeyField.data());

    lua_newtable(state);
    for (std::size_t index = 0; index < entry.items.size(); ++index)
    {
        PushItemPackageLookupItem(state, entry.items[index]);
        lua_rawseti(state, -2, static_cast<int>(index + 1));
    }
    lua_setfield(state, -2, kItemPackageItemsField.data());
}

void PushActorLookupTable(
    lua_State*                                      state,
    const std::vector<LuaCallbackActorLookupEntry>& entries,
    bool                                            keyedByName)
{
    lua_newtable(state);
    for (const LuaCallbackActorLookupEntry& entry : entries)
    {
        PushActorLookupEntry(state, entry);
        if (keyedByName)
        {
            lua_setfield(state, -2, entry.name.c_str());
            continue;
        }

        lua_rawseti(state, -2, static_cast<lua_Integer>(entry.actorId));
    }
}

void PushActorLookupTableByLookupKey(
    lua_State*                                      state,
    const std::vector<LuaCallbackActorLookupEntry>& entries)
{
    lua_newtable(state);
    for (const LuaCallbackActorLookupEntry& entry : entries)
    {
        PushActorLookupEntry(state, entry);
        lua_rawseti(state, -2, static_cast<lua_Integer>(entry.lookupKey));
    }
}

void PushQuestLookupTable(
    lua_State*                                      state,
    const std::vector<LuaCallbackQuestLookupEntry>& entries)
{
    lua_newtable(state);
    const int lookupTableIndex = AbsoluteIndex(state, -1);

    lua_newtable(state);
    const int questIdsTableIndex = AbsoluteIndex(state, -1);
    for (const LuaCallbackQuestLookupEntry& entry : entries)
    {
        PushQuestLookupEntry(state, entry);
        lua_rawseti(
            state,
            questIdsTableIndex,
            static_cast<lua_Integer>(entry.questId));
    }
    lua_setfield(state, lookupTableIndex, "ids");

    lua_newtable(state);
    const int questNamesTableIndex = AbsoluteIndex(state, -1);
    for (const LuaCallbackQuestLookupEntry& entry : entries)
    {
        const std::string nameKey = NameLookupKey(entry.name);
        if (nameKey.empty())
        {
            continue;
        }

        PushQuestLookupEntry(state, entry);
        lua_setfield(state, questNamesTableIndex, nameKey.c_str());
    }
    lua_setfield(state, lookupTableIndex, "names");
}

void PushEmptyQuestLookupTable(lua_State* state)
{
    lua_newtable(state);
    const int lookupTableIndex = AbsoluteIndex(state, -1);
    lua_newtable(state);
    lua_setfield(state, lookupTableIndex, "ids");
    lua_newtable(state);
    lua_setfield(state, lookupTableIndex, "names");
}

[[nodiscard]] int EnsureDynamicQuestLookupTable(lua_State* state, int rootTableIndex)
{
    const int absoluteRootTableIndex = AbsoluteIndex(state, rootTableIndex);
    lua_getfield(
        state,
        absoluteRootTableIndex,
        kDynamicQuestLookupField.data());
    if (lua_istable(state, -1) != 0)
    {
        return AbsoluteIndex(state, -1);
    }

    lua_pop(state, 1);
    PushEmptyQuestLookupTable(state);
    lua_pushvalue(state, -1);
    lua_setfield(
        state,
        absoluteRootTableIndex,
        kDynamicQuestLookupField.data());
    return AbsoluteIndex(state, -1);
}

[[nodiscard]] bool TryPushQuestLookupByNameOrId(
    lua_State* state,
    int        lookupTableIndex,
    int        argumentIndex)
{
    const int absoluteLookupTableIndex = AbsoluteIndex(state, lookupTableIndex);
    if (lua_istable(state, absoluteLookupTableIndex) == 0)
    {
        return false;
    }

    if (IsLuaInteger(state, argumentIndex))
    {
        const lua_Integer questId = lua_tointeger(state, argumentIndex);
        lua_getfield(state, absoluteLookupTableIndex, "ids");
        if (lua_istable(state, -1) == 0)
        {
            lua_pop(state, 1);
            return false;
        }

        lua_rawgeti(state, -1, static_cast<int>(questId));
        lua_remove(state, -2);
        if (lua_istable(state, -1) != 0)
        {
            return true;
        }

        lua_pop(state, 1);
        return false;
    }

    if (!IsLuaString(state, argumentIndex))
    {
        return false;
    }

    const std::string nameKey = NameLookupKey(StackString(state, argumentIndex));
    if (nameKey.empty())
    {
        return false;
    }

    lua_getfield(state, absoluteLookupTableIndex, "names");
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return false;
    }

    lua_getfield(state, -1, nameKey.c_str());
    lua_remove(state, -2);
    if (lua_istable(state, -1) != 0)
    {
        return true;
    }

    lua_pop(state, 1);
    return false;
}

[[nodiscard]] std::uint32_t ReadQuestLookupTableQuestId(
    lua_State* state,
    int        questTableIndex)
{
    lua_getfield(state, questTableIndex, "questId");
    const std::uint32_t questId = lua_isnumber(state, -1) != 0
                                      ? static_cast<std::uint32_t>(lua_tointeger(state, -1))
                                      : 0;
    lua_pop(state, 1);
    return questId;
}

[[nodiscard]] std::string ReadQuestLookupTableActorName(
    lua_State* state,
    int        questTableIndex)
{
    lua_getfield(state, questTableIndex, "actorName");
    std::string actorName;
    if (lua_isstring(state, -1) != 0)
    {
        actorName = StackString(state, -1);
    }
    lua_pop(state, 1);
    return actorName;
}

void StoreDynamicQuestLookupEntry(
    lua_State* state,
    int        rootTableIndex,
    int        questTableIndex)
{
    const std::uint32_t questId =
        ReadQuestLookupTableQuestId(state, questTableIndex);
    if (questId == 0)
    {
        return;
    }

    const int dynamicLookupIndex =
        EnsureDynamicQuestLookupTable(state, rootTableIndex);
    lua_getfield(state, dynamicLookupIndex, "ids");
    if (lua_istable(state, -1) != 0)
    {
        lua_pushvalue(state, questTableIndex);
        lua_rawseti(state, -2, static_cast<lua_Integer>(questId));
    }
    lua_pop(state, 1);

    const std::string actorName =
        ReadQuestLookupTableActorName(state, questTableIndex);
    const std::string nameKey = NameLookupKey(actorName);
    if (!nameKey.empty())
    {
        lua_getfield(state, dynamicLookupIndex, "names");
        if (lua_istable(state, -1) != 0)
        {
            lua_pushvalue(state, questTableIndex);
            lua_setfield(state, -2, nameKey.c_str());
        }
        lua_pop(state, 1);
    }

    lua_pop(state, 1);
}

void AddQuestLookupEntryFromArgument(
    lua_State* state,
    int        rootTableIndex,
    int        templateLookupTableIndex,
    int        argumentIndex)
{
    if (!IsLuaInteger(state, argumentIndex) && !IsLuaString(state, argumentIndex))
    {
        return;
    }

    if (TryPushQuestLookupByNameOrId(
            state,
            templateLookupTableIndex,
            argumentIndex))
    {
        const int questTableIndex = AbsoluteIndex(state, -1);
        StoreDynamicQuestLookupEntry(state, rootTableIndex, questTableIndex);
        lua_pop(state, 1);
        return;
    }

    if (!IsLuaInteger(state, argumentIndex))
    {
        return;
    }

    LuaCallbackQuestLookupEntry entry;
    entry.questId = static_cast<std::uint32_t>(lua_tointeger(state, argumentIndex));
    PushQuestLookupEntry(state, entry);
    const int questTableIndex = AbsoluteIndex(state, -1);
    StoreDynamicQuestLookupEntry(state, rootTableIndex, questTableIndex);
    lua_pop(state, 1);
}

void PushItemPackageLookupTable(
    lua_State*                                            state,
    const std::vector<LuaCallbackItemPackageLookupEntry>& entries)
{
    lua_newtable(state);
    for (const LuaCallbackItemPackageLookupEntry& entry : entries)
    {
        PushItemPackageLookupEntry(state, entry);
        lua_rawseti(state, -2, static_cast<lua_Integer>(entry.packageId));
    }
}

void PushStatusEffectLookupTable(
    lua_State*                                             state,
    const std::vector<LuaCallbackStatusEffectLookupEntry>& entries)
{
    lua_newtable(state);
    for (const LuaCallbackStatusEffectLookupEntry& entry : entries)
    {
        PushStatusEffectLookupEntry(state, entry);
        lua_rawseti(state, -2, static_cast<lua_Integer>(entry.statusEffectId));
    }
}

void PushItemLookupTable(
    lua_State*                               state,
    const std::vector<LuaCallbackItemEntry>& entries)
{
    lua_newtable(state);
    for (const LuaCallbackItemEntry& entry : entries)
    {
        PushItemEntry(state, entry);
        lua_rawseti(state, -2, static_cast<lua_Integer>(entry.itemId));
    }
}

void PushGuildleveLookupTable(
    lua_State*                                    state,
    const std::vector<LuaCallbackGuildleveEntry>& entries)
{
    lua_newtable(state);
    for (const LuaCallbackGuildleveEntry& entry : entries)
    {
        PushGuildleveEntry(state, entry);
        lua_rawseti(state, -2, static_cast<lua_Integer>(entry.guildleveId));
    }
}

void PushRecipeMaterialsTable(lua_State* state, const std::array<std::uint32_t, 8>& materials)
{
    lua_newtable(state);
    const int tableIndex = AbsoluteIndex(state, -1);
    for (std::size_t slot = 0; slot < materials.size(); ++slot)
    {
        lua_pushnumber(state, static_cast<lua_Number>(materials[slot]));
        lua_rawseti(state, tableIndex, static_cast<int>(slot + 1));
    }
}

// Supports recipe:getMaterials() and recipeToMatIdTable(recipe).
int ReturnRecipeGetMaterials(lua_State* state)
{
    const int argumentIndex = LuaFunctionArgumentIndex(state);
    if (lua_istable(state, argumentIndex) != 0)
    {
        lua_getfield(state, argumentIndex, "materials");
        if (lua_istable(state, -1) != 0)
        {
            return 1;
        }
        lua_pop(state, 1);
    }

    static constexpr std::array<std::uint32_t, 8> kZeroMaterials{};
    PushRecipeMaterialsTable(state, kZeroMaterials);
    return 1;
}

void PushRecipeEntry(lua_State* state, const LuaCallbackRecipeEntry& entry)
{
    lua_newtable(state);
    const int tableIndex = AbsoluteIndex(state, -1);

    lua_pushnumber(state, static_cast<lua_Number>(entry.id));
    lua_setfield(state, tableIndex, "id");
    lua_pushnumber(state, static_cast<lua_Number>(entry.resultItemId));
    lua_setfield(state, tableIndex, "resultItemID");
    lua_pushnumber(state, static_cast<lua_Number>(entry.resultQuantity));
    lua_setfield(state, tableIndex, "resultQuantity");
    lua_pushnumber(state, static_cast<lua_Number>(entry.crystalId1));
    lua_setfield(state, tableIndex, "crystalId1");
    lua_pushnumber(state, static_cast<lua_Number>(entry.crystalQuantity1));
    lua_setfield(state, tableIndex, "crystalQuantity1");
    lua_pushnumber(state, static_cast<lua_Number>(entry.crystalId2));
    lua_setfield(state, tableIndex, "crystalId2");
    lua_pushnumber(state, static_cast<lua_Number>(entry.crystalQuantity2));
    lua_setfield(state, tableIndex, "crystalQuantity2");
    lua_pushlstring(state, entry.job.data(), entry.job.size());
    lua_setfield(state, tableIndex, "job");
    lua_pushnumber(state, static_cast<lua_Number>(entry.level));
    lua_setfield(state, tableIndex, "level");
    // The current Lua recipe contract exposes a single tier.
    lua_pushnumber(state, 1);
    lua_setfield(state, tableIndex, "tier");

    PushRecipeMaterialsTable(state, entry.materials);
    lua_setfield(state, tableIndex, "materials");

    lua_pushcclosure(state, ReturnRecipeGetMaterials, 0);
    lua_setfield(state, tableIndex, "getMaterials");
}

void PushRecipeLookupTableById(
    lua_State*                                 state,
    const std::vector<LuaCallbackRecipeEntry>& entries)
{
    lua_newtable(state);
    const int tableIndex = AbsoluteIndex(state, -1);
    for (const LuaCallbackRecipeEntry& entry : entries)
    {
        PushRecipeEntry(state, entry);
        lua_rawseti(state, tableIndex, static_cast<int>(entry.id));
    }
}

int ReturnRecipeLookupById(lua_State* state)
{
    const int argumentIndex = LuaFunctionArgumentIndex(state);
    CheckOptionalIntegerArgument(state, argumentIndex);
    if (!IsLuaInteger(state, argumentIndex))
    {
        lua_pushnil(state);
        return 1;
    }

    const lua_Integer recipeId = lua_tointeger(state, argumentIndex);
    lua_rawgeti(state, lua_upvalueindex(1), static_cast<int>(recipeId));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
    }

    return 1;
}

// Order-insensitive: empty slots are dropped and the rest sorted so a recipe
// is found whichever order the client selected its materials. Delimited so
// distinct multisets never collide.
std::string BuildRecipeMatsKey(const std::array<std::uint32_t, 8>& materials)
{
    std::array<std::uint32_t, 8> sorted = materials;
    std::sort(sorted.begin(), sorted.end());

    std::string key;
    key.reserve(sorted.size() * 11);
    for (const std::uint32_t material : sorted)
    {
        if (material == 0)
        {
            continue;
        }
        if (!key.empty())
        {
            key.push_back('|');
        }
        key += std::to_string(material);
    }
    return key;
}

void PushRecipeLookupTableByMats(
    lua_State*                                 state,
    const std::vector<LuaCallbackRecipeEntry>& entries)
{
    lua_newtable(state);
    const int groupsIndex = AbsoluteIndex(state, -1);
    for (const LuaCallbackRecipeEntry& entry : entries)
    {
        const std::string key = BuildRecipeMatsKey(entry.materials);
        lua_getfield(state, groupsIndex, key.c_str());
        int groupIndex;
        if (lua_istable(state, -1) != 0)
        {
            groupIndex = AbsoluteIndex(state, -1);
        }
        else
        {
            lua_pop(state, 1);
            lua_newtable(state);
            groupIndex = AbsoluteIndex(state, -1);
            lua_pushvalue(state, groupIndex);
            lua_setfield(state, groupsIndex, key.c_str());
        }

        const std::size_t nextIndex = RawLength(state, groupIndex) + 1;
        PushRecipeEntry(state, entry);
        lua_rawseti(state, groupIndex, static_cast<int>(nextIndex));
        lua_pop(state, 1);
    }
}

int ReturnRecipeLookupByMats(lua_State* state)
{
    const int startIndex = LuaFunctionArgumentIndex(state);

    std::array<std::uint32_t, 8> materials{};
    for (std::size_t slot = 0; slot < materials.size(); ++slot)
    {
        const int stackIndex = startIndex + static_cast<int>(slot);
        CheckOptionalIntegerArgument(state, stackIndex);
        if (IsLuaInteger(state, stackIndex))
        {
            const lua_Integer value = lua_tointeger(state, stackIndex);
            materials[slot]         = value > 0 ? static_cast<std::uint32_t>(value) : 0;
        }
    }

    const std::string key = BuildRecipeMatsKey(materials);
    lua_getfield(state, lua_upvalueindex(1), key.c_str());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
    }

    return 1;
}

// Result ids of up to eight recipes, ending at the last one. No zero padding: a numeric 0
// in A2 is non-nil, so the client takes the candidate list branch with a single recipe:
// xivl-client-scripts:docs/craft-start-selection-contract.md, Several recipe candidates.
int ReturnRecipesToItemIdTable(lua_State* state)
{
    const int  argumentIndex = LuaFunctionArgumentIndex(state);
    const bool hasRecipes    = lua_istable(state, argumentIndex) != 0;

    std::array<lua_Number, 8> resultItemIds{};
    std::size_t               count = 0;
    for (std::size_t slot = 0; hasRecipes && slot < resultItemIds.size(); ++slot)
    {
        lua_rawgeti(state, argumentIndex, static_cast<int>(slot + 1));
        if (lua_istable(state, -1) != 0)
        {
            lua_getfield(state, -1, "resultItemID");
            if (lua_isnumber(state, -1) != 0)
            {
                resultItemIds[slot] = lua_tonumber(state, -1);
                count               = slot + 1;
            }
            lua_pop(state, 1);
        }
        lua_pop(state, 1);
    }

    lua_newtable(state);
    const int outputIndex = AbsoluteIndex(state, -1);
    for (std::size_t slot = 0; slot < count; ++slot)
    {
        lua_pushnumber(state, resultItemIds[slot]);
        lua_rawseti(state, outputIndex, static_cast<int>(slot + 1));
    }

    return 1;
}

int ReturnActorLookupByName(lua_State* state)
{
    const int argumentIndex = LuaFunctionArgumentIndex(state);
    CheckOptionalStringArgument(state, argumentIndex);
    if (!IsLuaString(state, argumentIndex))
    {
        lua_pushnil(state);
        return 1;
    }

    lua_getfield(state, lua_upvalueindex(1), StackString(state, argumentIndex).c_str());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
    }

    return 1;
}

int ReturnStatusEffectLookupById(lua_State* state)
{
    const int argumentIndex = LuaFunctionArgumentIndex(state);
    CheckOptionalIntegerArgument(state, argumentIndex);
    CheckOptionalIntegerArgument(state, argumentIndex + 1);
    if (!IsLuaInteger(state, argumentIndex))
    {
        lua_pushnil(state);
        return 1;
    }

    const lua_Integer statusEffectId = lua_tointeger(state, argumentIndex);
    lua_rawgeti(state, lua_upvalueindex(1), static_cast<int>(statusEffectId));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
        return 1;
    }

    const int tierIndex = argumentIndex + 1;
    if (IsLuaInteger(state, tierIndex))
    {
        const lua_Integer expectedTier = lua_tointeger(state, tierIndex);
        // 0xFF is the wildcard tier: match any tier, skipping the check.
        constexpr lua_Integer kStatusEffectTierWildcard = 0xFF;
        if (expectedTier != kStatusEffectTierWildcard)
        {
            lua_getfield(state, -1, "tier");
            const lua_Integer actualTier =
                lua_isnumber(state, -1) != 0 ? lua_tointeger(state, -1) : -1;
            lua_pop(state, 1);
            if (actualTier != expectedTier)
            {
                lua_pop(state, 1);
                lua_pushnil(state);
            }
        }
    }

    return 1;
}

int ReturnQuestLookupByNameOrId(lua_State* state)
{
    const int argumentIndex = LuaFunctionArgumentIndex(state);
    CheckOptionalIntegerOrStringArgument(state, argumentIndex);
    if (!IsLuaInteger(state, argumentIndex) && !IsLuaString(state, argumentIndex))
    {
        lua_pushnil(state);
        return 1;
    }

    if (lua_istable(state, 1) != 0)
    {
        const int rootTableIndex = AbsoluteIndex(state, 1);
        lua_getfield(state, rootTableIndex, kDynamicQuestLookupField.data());
        const int dynamicLookupIndex = AbsoluteIndex(state, -1);
        if (lua_istable(state, dynamicLookupIndex) != 0 && TryPushQuestLookupByNameOrId(
                                                               state,
                                                               dynamicLookupIndex,
                                                               argumentIndex))
        {
            lua_remove(state, dynamicLookupIndex);
            return 1;
        }

        lua_pop(state, 1);
    }

    if (TryPushQuestLookupByNameOrId(
            state,
            lua_upvalueindex(1),
            argumentIndex))
    {
        return 1;
    }

    lua_pushnil(state);
    return 1;
}

int ReturnItemLookupById(lua_State* state)
{
    const int argumentIndex = LuaFunctionArgumentIndex(state);
    CheckOptionalIntegerOrStringArgument(state, argumentIndex);
    if (!IsLuaInteger(state, argumentIndex))
    {
        if (!IsLuaString(state, argumentIndex))
        {
            lua_pushnil(state);
            return 1;
        }
        std::size_t       length = 0;
        const char*       text   = lua_tolstring(state, argumentIndex, &length);
        const std::string wanted = NameLookupKey(std::string_view(text, length));
        if (wanted.empty())
        {
            lua_pushnil(state);
            return 1;
        }
        lua_Integer              matched   = 0;
        bool                     ambiguous = false;
        std::vector<lua_Integer> candidates;
        lua_pushnil(state);
        while (lua_next(state, lua_upvalueindex(1)) != 0)
        {
            lua_getfield(state, -1, "name");
            std::size_t nameLength = 0;
            const char* name       = lua_tolstring(state, -1, &nameLength);
            if (name != nullptr && NameLookupKey(std::string_view(name, nameLength)) == wanted)
            {
                const lua_Integer id = lua_tointeger(state, -3);
                ambiguous            = ambiguous || (matched != 0 && matched != id);
                matched              = id;
                candidates.push_back(id);
            }
            lua_pop(state, 2);
        }
        if (ambiguous)
        {
            std::sort(candidates.begin(), candidates.end());
            candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
            lua_pushnil(state);
            lua_newtable(state);
            for (std::size_t index = 0; index < candidates.size(); ++index)
            {
                lua_pushinteger(state, candidates[index]);
                lua_rawseti(state, -2, static_cast<int>(index + 1));
            }
            return 2;
        }
        if (matched == 0)
        {
            lua_pushnil(state);
        }
        else
        {
            lua_rawgeti(state, lua_upvalueindex(1), static_cast<int>(matched));
        }
        return 1;
    }

    const lua_Integer itemId = lua_tointeger(state, argumentIndex);
    lua_rawgeti(state, lua_upvalueindex(1), static_cast<int>(itemId));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
    }

    return 1;
}

struct ItemLookupCatalog
{
    explicit ItemLookupCatalog(const std::vector<LuaCallbackItemEntry>& source)
    : entries(source)
    {
        for (std::size_t index = 0; index < entries.size(); ++index)
        {
            // Lua's integer table API and the eager lookup use the same int key.
            indices.insert_or_assign(static_cast<int>(entries[index].itemId), index);
        }
    }

    std::vector<LuaCallbackItemEntry>    entries;
    std::unordered_map<int, std::size_t> indices;
};

using ItemLookupCatalogPtr = std::shared_ptr<const ItemLookupCatalog>;

bool SameItemCatalog(
    const ItemLookupCatalog&                 catalog,
    const std::vector<LuaCallbackItemEntry>& entries)
{
    return catalog.entries.size() == entries.size() &&
           std::equal(catalog.entries.begin(), catalog.entries.end(), entries.begin(), [](const LuaCallbackItemEntry& left, const LuaCallbackItemEntry& right)
                      {
                          return left.itemId == right.itemId && left.name == right.name &&
                                 left.category == right.category && left.maxStack == right.maxStack &&
                                 left.sellPrice == right.sellPrice && left.isRare == right.isRare &&
                                 left.isExclusive == right.isExclusive && left.mainSkill == right.mainSkill &&
                                 left.durability == right.durability && left.equipmentLevel == right.equipmentLevel &&
                                 left.isRepairable == right.isRepairable && left.npcRepairPrice == right.npcRepairPrice &&
                                 left.repairItem == right.repairItem && left.repairItemQuantity == right.repairItemQuantity &&
                                 left.repairSkill == right.repairSkill && left.repairLevel == right.repairLevel;
                      });
}

int ReleaseItemLookupCatalog(lua_State* state)
{
    static_cast<ItemLookupCatalogPtr*>(lua_touserdata(state, 1))->~ItemLookupCatalogPtr();
    return 0;
}

void MaterializeItemLookupRow(lua_State* state, int key, const LuaCallbackItemEntry& entry)
{
    lua_rawgeti(state, lua_upvalueindex(1), key);
    const bool present = lua_isnil(state, -1) == 0;
    lua_pop(state, 1);
    if (!present)
    {
        PushItemEntry(state, entry);
        lua_rawseti(state, lua_upvalueindex(1), key);
    }
}

int ReturnLazyItemLookupById(lua_State* state)
{
    const auto& catalog = **static_cast<ItemLookupCatalogPtr*>(
        lua_touserdata(state, lua_upvalueindex(2)));
    const int argumentIndex = LuaFunctionArgumentIndex(state);
    CheckOptionalIntegerOrStringArgument(state, argumentIndex);
    if (IsLuaInteger(state, argumentIndex))
    {
        const int  key   = static_cast<int>(lua_tointeger(state, argumentIndex));
        const auto found = catalog.indices.find(key);
        if (found != catalog.indices.end())
        {
            MaterializeItemLookupRow(state, key, catalog.entries[found->second]);
        }
    }
    else if (IsLuaString(state, argumentIndex))
    {
        // Names can be edited by scripts. Materialize missing rows before the
        // existing scan so edits and ambiguous names retain their eager meaning.
        for (const auto& [key, index] : catalog.indices)
        {
            MaterializeItemLookupRow(state, key, catalog.entries[index]);
        }
    }
    return ReturnItemLookupById(state);
}

void PushLazyItemLookupFunction(lua_State* state, const ItemLookupCatalogPtr& catalog)
{
    // Exposed rows are fresh on every installation; only native data is shared.
    lua_newtable(state);
    void* storage = lua_newuserdata(state, sizeof(ItemLookupCatalogPtr));
    new (storage) ItemLookupCatalogPtr(catalog);
    if (luaL_newmetatable(state, "bahamut.ItemLookupCatalog") != 0)
    {
        lua_pushcfunction(state, ReleaseItemLookupCatalog);
        lua_setfield(state, -2, "__gc");
    }
    lua_setmetatable(state, -2);
    lua_pushcclosure(state, ReturnLazyItemLookupById, 2);
}

int ReturnGuildleveLookupById(lua_State* state)
{
    const int argumentIndex = LuaFunctionArgumentIndex(state);
    CheckOptionalIntegerArgument(state, argumentIndex);
    if (!IsLuaInteger(state, argumentIndex))
    {
        lua_pushnil(state);
        return 1;
    }

    const lua_Integer guildleveId = lua_tointeger(state, argumentIndex);
    lua_rawgeti(state, lua_upvalueindex(1), static_cast<int>(guildleveId));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
    }
    return 1;
}

[[nodiscard]] std::uint64_t ReadTableUnsignedField(
    lua_State*       state,
    int              tableIndex,
    std::string_view fieldName)
{
    lua_getfield(state, tableIndex, fieldName.data());
    const std::uint64_t value = lua_isnumber(state, -1) != 0
                                    ? static_cast<std::uint64_t>(lua_tointeger(state, -1))
                                    : 0;
    lua_pop(state, 1);
    return value;
}

[[nodiscard]] std::uint64_t GetItemPackageQuantity(
    lua_State*    state,
    int           packageIndex,
    std::uint32_t itemId,
    std::uint16_t quality)
{
    lua_getfield(state, packageIndex, kItemPackageItemsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return 0;
    }

    const int         itemsIndex = AbsoluteIndex(state, -1);
    const std::size_t itemCount  = RawLength(state, itemsIndex);
    std::uint64_t     quantity   = 0;

    for (std::size_t index = 1; index <= itemCount; ++index)
    {
        lua_rawgeti(state, itemsIndex, static_cast<int>(index));
        if (lua_istable(state, -1) == 0)
        {
            lua_pop(state, 1);
            continue;
        }

        const std::uint32_t packageItemId =
            static_cast<std::uint32_t>(ReadTableUnsignedField(state, -1, "itemId"));
        const std::uint16_t packageItemQuality =
            static_cast<std::uint16_t>(ReadTableUnsignedField(state, -1, "quality"));
        if (packageItemId == itemId && packageItemQuality == quality)
        {
            quantity += ReadTableUnsignedField(state, -1, "quantity");
        }

        lua_pop(state, 1);
    }

    lua_pop(state, 1);
    return quantity;
}

[[nodiscard]] bool ReadTableBooleanField(
    lua_State*       state,
    int              tableIndex,
    std::string_view fieldName)
{
    lua_getfield(state, tableIndex, fieldName.data());
    const bool value = lua_toboolean(state, -1) != 0;
    lua_pop(state, 1);
    return value;
}

[[nodiscard]] std::uint64_t ReadStackNumberOr(
    lua_State*    state,
    int           index,
    std::uint64_t fallback)
{
    return IsLuaInteger(state, index)
               ? static_cast<std::uint64_t>(lua_tointeger(state, index))
               : fallback;
}

// Missing or nonnumeric parallel entries use the AddItems default.
[[nodiscard]] std::optional<std::uint64_t> ReadTableNumberElement(
    lua_State*  state,
    int         tableIndex,
    std::size_t index)
{
    if (lua_istable(state, tableIndex) == 0)
    {
        return std::nullopt;
    }

    lua_rawgeti(state, tableIndex, static_cast<int>(index));
    std::optional<std::uint64_t> value;
    if (IsLuaInteger(state, -1))
    {
        value = static_cast<std::uint64_t>(lua_tointeger(state, -1));
    }

    lua_pop(state, 1);
    return value;
}

struct LuaMirrorItem
{
    std::uint32_t itemId   = 0;
    std::uint32_t quantity = 0;
    std::uint16_t quality  = 0;
};

struct LuaMirrorAdd
{
    std::uint32_t itemId   = 0;
    std::uint32_t quantity = 0;
    std::uint16_t quality  = 1;
};

enum class LuaMirrorAddError
{
    None,
    Full,
    AlreadyHasUnique
};

struct LuaMirrorAddResult
{
    LuaMirrorAddError          error = LuaMirrorAddError::None;
    std::vector<LuaMirrorItem> items;
};

struct LuaMirrorItemCatalog
{
    std::uint32_t maxStack    = 0;
    bool          isRare      = false;
    bool          isExclusive = false;
};

[[nodiscard]] LuaMirrorItemCatalog LookupLuaMirrorItemCatalog(
    lua_State*    state,
    std::uint32_t itemId,
    int           lookupTableIndex)
{
    LuaMirrorItemCatalog metadata;
    const int            top = lua_gettop(state);
    lua_pushvalue(state, lookupTableIndex);
    if (lua_istable(state, -1) == 0)
    {
        lua_settop(state, top);
        return metadata;
    }

    lua_rawgeti(state, -1, static_cast<lua_Integer>(itemId));
    if (lua_istable(state, -1) == 0)
    {
        lua_settop(state, top);
        return metadata;
    }

    metadata.maxStack    = static_cast<std::uint32_t>(ReadTableUnsignedField(state, -1, "maxStack"));
    metadata.isRare      = ReadTableBooleanField(state, -1, "isRare");
    metadata.isExclusive = ReadTableBooleanField(state, -1, "isExclusive");
    lua_settop(state, top);
    return metadata;
}

[[nodiscard]] std::vector<LuaMirrorItem> ReadLuaMirrorItems(lua_State* state, int packageIndex)
{
    std::vector<LuaMirrorItem> items;
    lua_getfield(state, packageIndex, kItemPackageItemsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return items;
    }

    const int         itemsIndex = AbsoluteIndex(state, -1);
    const std::size_t itemCount  = RawLength(state, itemsIndex);
    items.reserve(itemCount);
    for (std::size_t index = 1; index <= itemCount; ++index)
    {
        lua_rawgeti(state, itemsIndex, static_cast<int>(index));
        if (lua_istable(state, -1) != 0)
        {
            items.push_back({ static_cast<std::uint32_t>(ReadTableUnsignedField(state, -1, "itemId")),
                              static_cast<std::uint32_t>(ReadTableUnsignedField(state, -1, "quantity")),
                              static_cast<std::uint16_t>(ReadTableUnsignedField(state, -1, "quality")) });
        }
        lua_pop(state, 1);
    }
    lua_pop(state, 1);
    return items;
}

[[nodiscard]] LuaMirrorAddResult SimulateLuaMirrorAdds(
    lua_State*                    state,
    int                           packageIndex,
    int                           itemCatalogTableIndex,
    std::span<const LuaMirrorAdd> additions)
{
    LuaMirrorAddResult result;
    result.items                 = ReadLuaMirrorItems(state, packageIndex);
    const std::uint64_t capacity = ReadTableUnsignedField(state, packageIndex, kItemPackageCapacityField);
    const bool          accumulatesByKey =
        ReadTableBooleanField(state, packageIndex, kItemPackageAccumulatesByKeyField);
    for (const LuaMirrorAdd& add : additions)
    {
        if (add.quantity == 0)
        {
            continue;
        }

        if (accumulatesByKey)
        {
            const auto found = std::find_if(result.items.begin(), result.items.end(), [&add](const LuaMirrorItem& item)
                                            {
                                                return item.itemId == add.itemId && item.quality == add.quality;
                                            });
            if (found != result.items.end())
            {
                found->quantity = static_cast<std::uint32_t>(std::min<std::uint64_t>(
                    std::numeric_limits<std::uint32_t>::max(),
                    static_cast<std::uint64_t>(found->quantity) + add.quantity));
                continue;
            }
            if (capacity != 0 && result.items.size() >= capacity)
            {
                result.error = LuaMirrorAddError::Full;
                return result;
            }
            result.items.push_back({ add.itemId, add.quantity, add.quality });
            continue;
        }

        const LuaMirrorItemCatalog metadata =
            LookupLuaMirrorItemCatalog(state, add.itemId, itemCatalogTableIndex);
        if (metadata.isRare &&
            std::any_of(result.items.begin(), result.items.end(), [&add](const LuaMirrorItem& item)
                        {
                            return item.itemId == add.itemId;
                        }))
        {
            result.error = LuaMirrorAddError::AlreadyHasUnique;
            return result;
        }

        const std::uint64_t maxStack  = metadata.maxStack == 0
                                            ? std::numeric_limits<std::uint32_t>::max()
                                            : metadata.maxStack;
        std::uint64_t       remaining = add.quantity;
        for (LuaMirrorItem& item : result.items)
        {
            if (remaining == 0 || item.itemId != add.itemId || item.quality != add.quality || item.quantity >= maxStack)
            {
                continue;
            }
            const std::uint64_t added = std::min(maxStack - item.quantity, remaining);
            item.quantity             = static_cast<std::uint32_t>(item.quantity + added);
            remaining -= added;
        }

        const std::uint64_t rowsNeeded = remaining == 0 ? 0 : (remaining + maxStack - 1) / maxStack;
        if (capacity != 0 && result.items.size() + rowsNeeded > capacity)
        {
            result.error = LuaMirrorAddError::Full;
            return result;
        }
        while (remaining > 0)
        {
            const std::uint32_t rowQuantity = static_cast<std::uint32_t>(std::min(maxStack, remaining));
            result.items.push_back({ add.itemId, rowQuantity, add.quality });
            remaining -= rowQuantity;
        }
    }
    return result;
}

void WriteLuaMirrorItems(lua_State* state, int packageIndex, const std::vector<LuaMirrorItem>& items)
{
    lua_newtable(state);
    const int itemsIndex = AbsoluteIndex(state, -1);
    for (std::size_t index = 0; index < items.size(); ++index)
    {
        lua_newtable(state);
        lua_pushinteger(state, static_cast<lua_Integer>(items[index].itemId));
        lua_setfield(state, -2, "itemId");
        lua_pushinteger(state, static_cast<lua_Integer>(items[index].quantity));
        lua_setfield(state, -2, "quantity");
        lua_pushinteger(state, static_cast<lua_Integer>(items[index].quality));
        lua_setfield(state, -2, "quality");
        lua_rawseti(state, itemsIndex, static_cast<int>(index + 1));
    }
    lua_setfield(state, packageIndex, kItemPackageItemsField.data());
    lua_pushinteger(state, static_cast<lua_Integer>(items.size()));
    lua_setfield(state, packageIndex, kItemPackageCountField.data());
}

// Every entry of a recorded parallel table must be a whole number in [0, upperExclusive),
// which is what the action decoder accepts.
void CheckLuaMirrorNumberTable(lua_State* state, int tableIndex, lua_Number upperExclusive)
{
    const int table = AbsoluteIndex(state, tableIndex);
    lua_pushnil(state);
    while (lua_next(state, table) != 0)
    {
        if (!IsLuaInteger(state, -2))
        {
            static_cast<void>(luaL_argerror(state, tableIndex, "table of integers expected"));
        }
        if (!IsLuaInteger(state, -1) || lua_tonumber(state, -1) < 0 || lua_tonumber(state, -1) >= upperExclusive)
        {
            static_cast<void>(luaL_argerror(state, tableIndex, "table of in-range integers expected"));
        }
        lua_pop(state, 1);
    }
}

// Raises unless the decoder would accept the add, so the mirror never shows a
// grant that is then dropped.
void CheckLuaMirrorAddArguments(lua_State* state, int argumentIndex)
{
    if (lua_istable(state, argumentIndex) == 0)
    {
        if (IsLuaAbsent(state, argumentIndex))
        {
            static_cast<void>(luaL_argerror(state, argumentIndex, "integer expected"));
        }
        CheckOptionalIntegerInRange(state, argumentIndex, 0, kUint32Bound);
        CheckOptionalIntegerInRange(state, argumentIndex + 1, 0, kUint32Bound);
        CheckOptionalIntegerInRange(state, argumentIndex + 2, 0, kUint16Bound);
        return;
    }

    CheckLuaMirrorNumberTable(state, argumentIndex, kUint32Bound);
    const std::array<lua_Number, 2> bounds = { kUint32Bound, kUint16Bound };
    for (int offset = 1; offset <= 2; ++offset)
    {
        const int index = argumentIndex + offset;
        if (IsLuaAbsent(state, index))
        {
            continue;
        }
        if (lua_istable(state, index) == 0)
        {
            static_cast<void>(luaL_argerror(state, index, "table expected"));
        }
        CheckLuaMirrorNumberTable(state, index, bounds[static_cast<std::size_t>(offset - 1)]);
    }
}

[[nodiscard]] std::vector<LuaMirrorAdd> ReadLuaMirrorAdds(lua_State* state, int argumentIndex)
{
    std::vector<LuaMirrorAdd> additions;
    if (lua_istable(state, argumentIndex) == 0)
    {
        additions.push_back({ static_cast<std::uint32_t>(ReadStackNumberOr(state, argumentIndex, 0)),
                              static_cast<std::uint32_t>(ReadStackNumberOr(state, argumentIndex + 1, 1)),
                              static_cast<std::uint16_t>(ReadStackNumberOr(state, argumentIndex + 2, 1)) });
        return additions;
    }

    const int         quantitiesArgument = argumentIndex + 1;
    const int         qualitiesArgument  = argumentIndex + 2;
    const std::size_t count              = RawLength(state, argumentIndex);
    additions.reserve(count);
    for (std::size_t index = 1; index <= count; ++index)
    {
        additions.push_back({ static_cast<std::uint32_t>(ReadTableNumberElement(state, argumentIndex, index).value_or(0)),
                              static_cast<std::uint32_t>(ReadTableNumberElement(state, quantitiesArgument, index).value_or(1)),
                              static_cast<std::uint16_t>(ReadTableNumberElement(state, qualitiesArgument, index).value_or(1)) });
    }
    return additions;
}

int ReturnItemPackageHasItem(lua_State* state)
{
    const int itemArgumentIndex = LuaFunctionArgumentIndex(state);
    CheckOptionalIntegerInRange(state, itemArgumentIndex, 0, kUint32Bound);
    CheckOptionalIntegerInRange(state, itemArgumentIndex + 1, 0, kUint32Bound);
    CheckOptionalIntegerInRange(state, itemArgumentIndex + 2, 0, kUint16Bound);
    if (!IsLuaInteger(state, itemArgumentIndex))
    {
        lua_pushboolean(state, 0);
        return 1;
    }

    const std::uint32_t itemId =
        static_cast<std::uint32_t>(lua_tointeger(state, itemArgumentIndex));
    const int           quantityArgumentIndex = itemArgumentIndex + 1;
    const std::uint64_t minQuantity =
        IsLuaInteger(state, quantityArgumentIndex)
            ? static_cast<std::uint64_t>(lua_tointeger(state, quantityArgumentIndex))
            : 1;
    const int           qualityArgumentIndex = itemArgumentIndex + 2;
    const std::uint16_t quality =
        IsLuaInteger(state, qualityArgumentIndex)
            ? static_cast<std::uint16_t>(lua_tointeger(state, qualityArgumentIndex))
            : 1;

    const std::uint64_t quantity =
        GetItemPackageQuantity(state, lua_upvalueindex(1), itemId, quality);
    lua_pushboolean(state, quantity >= minQuantity ? 1 : 0);
    return 1;
}

int ReturnItemPackageQuantity(lua_State* state)
{
    const int itemArgumentIndex = LuaFunctionArgumentIndex(state);
    CheckOptionalIntegerInRange(state, itemArgumentIndex, 0, kUint32Bound);
    CheckOptionalIntegerInRange(state, itemArgumentIndex + 1, 0, kUint16Bound);
    if (!IsLuaInteger(state, itemArgumentIndex))
    {
        lua_pushnumber(state, 0);
        return 1;
    }

    const std::uint32_t itemId =
        static_cast<std::uint32_t>(lua_tointeger(state, itemArgumentIndex));
    const int           qualityArgumentIndex = itemArgumentIndex + 1;
    const std::uint16_t quality =
        IsLuaInteger(state, qualityArgumentIndex)
            ? static_cast<std::uint16_t>(lua_tointeger(state, qualityArgumentIndex))
            : 1;
    const std::uint64_t quantity =
        GetItemPackageQuantity(state, lua_upvalueindex(1), itemId, quality);
    lua_pushnumber(state, static_cast<lua_Number>(quantity));
    return 1;
}

int ReturnItemPackageItemAtSlot(lua_State* state)
{
    const int slotArgumentIndex = LuaFunctionArgumentIndex(state);
    // A negative slot is a miss; the upper bound keeps slot + 1 inside int.
    CheckOptionalIntegerInRange(state, slotArgumentIndex, -2147483648.0, 2147483647.0);
    if (!IsLuaInteger(state, slotArgumentIndex))
    {
        lua_pushnil(state);
        return 1;
    }

    const lua_Integer slot = lua_tointeger(state, slotArgumentIndex);
    if (slot < 0)
    {
        lua_pushnil(state);
        return 1;
    }

    lua_getfield(state, lua_upvalueindex(1), kItemPackageItemsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
        return 1;
    }

    lua_rawgeti(state, -1, static_cast<int>(slot + 1));
    lua_remove(state, -2);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
    }

    return 1;
}

int RecordItemPackageAddWithLeadingNumberReturnCode(lua_State* state)
{
    const int argumentIndex = LuaFunctionArgumentIndex(state);
    CheckLuaMirrorAddArguments(state, argumentIndex);
    const std::vector<LuaMirrorAdd> additions  = ReadLuaMirrorAdds(state, argumentIndex);
    LuaMirrorAddResult              projection = SimulateLuaMirrorAdds(
        state,
        lua_upvalueindex(4),
        lua_upvalueindex(5),
        std::span<const LuaMirrorAdd>(additions.data(), additions.size()));
    if (projection.error == LuaMirrorAddError::Full)
    {
        lua_pushinteger(state, static_cast<lua_Integer>(InvError::Full));
        return 1;
    }
    if (projection.error == LuaMirrorAddError::AlreadyHasUnique)
    {
        lua_pushinteger(state, static_cast<lua_Integer>(InvError::AlreadyHasUnique));
        return 1;
    }

    static_cast<void>(RecordCallbackCallWithLeadingNumber(state));
    WriteLuaMirrorItems(state, lua_upvalueindex(4), projection.items);
    lua_pushinteger(state, static_cast<lua_Integer>(InvError::Success));
    return 1;
}

void PushItemPackageFunction(
    lua_State*       state,
    int              rootTableIndex,
    int              outputTableIndex,
    int              packageDataIndex,
    std::uint32_t    packageId,
    int              itemCatalogTableIndex,
    std::string_view functionName)
{
    lua_pushvalue(state, rootTableIndex);
    lua_pushnumber(state, static_cast<lua_Number>(packageId));
    lua_pushlstring(state, functionName.data(), functionName.size());
    if (functionName == kItemPackageAddItemFunction || functionName == kItemPackageAddItemsFunction)
    {
        lua_pushvalue(state, packageDataIndex);
        lua_pushvalue(state, itemCatalogTableIndex);
        lua_pushcclosure(state, RecordItemPackageAddWithLeadingNumberReturnCode, 5);
        lua_setfield(state, outputTableIndex, std::string(functionName).c_str());
        return;
    }

    lua_pushcclosure(state, RecordCallbackCallWithLeadingNumber, 3);
    lua_setfield(state, outputTableIndex, std::string(functionName).c_str());
}

void PushItemPackageRuntimeTable(
    lua_State*    state,
    int           rootTableIndex,
    int           packageDataIndex,
    std::uint32_t packageId,
    int           functionTableIndex,
    int           itemCatalogTableIndex)
{
    lua_newtable(state);
    const int outputTableIndex = AbsoluteIndex(state, -1);

    lua_pushnumber(state, static_cast<lua_Number>(packageId));
    lua_setfield(state, outputTableIndex, "packageId");
    lua_getfield(state, packageDataIndex, kItemPackageCapacityField.data());
    lua_setfield(state, outputTableIndex, kItemPackageCapacityField.data());
    lua_getfield(state, packageDataIndex, kItemPackageCountField.data());
    lua_setfield(state, outputTableIndex, kItemPackageCountField.data());
    lua_getfield(state, packageDataIndex, kItemPackageAccumulatesByKeyField.data());
    lua_setfield(state, outputTableIndex, kItemPackageAccumulatesByKeyField.data());
    lua_getfield(state, packageDataIndex, kItemPackageItemsField.data());
    lua_setfield(state, outputTableIndex, kItemPackageItemsField.data());

    lua_pushvalue(state, packageDataIndex);
    lua_pushcclosure(state, ReturnItemPackageHasItem, 1);
    lua_setfield(state, outputTableIndex, kItemPackageHasItemFunction.data());

    lua_pushvalue(state, packageDataIndex);
    lua_pushcclosure(state, ReturnItemPackageQuantity, 1);
    lua_setfield(state, outputTableIndex, kItemPackageGetItemQuantityFunction.data());

    lua_pushvalue(state, packageDataIndex);
    lua_pushcclosure(state, ReturnItemPackageItemAtSlot, 1);
    lua_setfield(state, outputTableIndex, kItemPackageGetItemAtSlotFunction.data());

    const std::size_t functionCount = RawLength(state, functionTableIndex);
    for (std::size_t index = 1; index <= functionCount; ++index)
    {
        lua_rawgeti(state, functionTableIndex, static_cast<int>(index));
        const std::string functionName = StackString(state, -1);
        lua_pop(state, 1);
        if (functionName.empty())
        {
            continue;
        }

        PushItemPackageFunction(
            state,
            rootTableIndex,
            outputTableIndex,
            packageDataIndex,
            packageId,
            itemCatalogTableIndex,
            functionName);
    }
}

int ReturnItemPackageLookupById(lua_State* state)
{
    const int rootTableIndex = 1;
    const int argumentIndex  = LuaFunctionArgumentIndex(state);
    CheckOptionalIntegerInRange(state, argumentIndex, 0, kUint32Bound);
    if (lua_istable(state, rootTableIndex) == 0 || !IsLuaInteger(state, argumentIndex))
    {
        lua_newtable(state);
        return 1;
    }

    const std::uint32_t packageId =
        static_cast<std::uint32_t>(lua_tointeger(state, argumentIndex));
    lua_rawgeti(state, lua_upvalueindex(1), static_cast<lua_Integer>(packageId));
    const int packageDataIndex = AbsoluteIndex(state, -1);
    if (lua_istable(state, packageDataIndex) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        const int fallbackPackageIndex = AbsoluteIndex(state, -1);
        lua_pushnumber(state, static_cast<lua_Number>(packageId));
        lua_setfield(state, fallbackPackageIndex, "packageId");
        lua_pushnumber(state, 0);
        lua_setfield(state, fallbackPackageIndex, kItemPackageCapacityField.data());
        lua_pushnumber(state, 0);
        lua_setfield(state, fallbackPackageIndex, kItemPackageCountField.data());
        lua_newtable(state);
        lua_setfield(state, fallbackPackageIndex, kItemPackageItemsField.data());
        PushItemPackageRuntimeTable(
            state,
            rootTableIndex,
            fallbackPackageIndex,
            packageId,
            lua_upvalueindex(2),
            lua_upvalueindex(3));
        lua_remove(state, fallbackPackageIndex);
        return 1;
    }

    PushItemPackageRuntimeTable(
        state,
        rootTableIndex,
        packageDataIndex,
        packageId,
        lua_upvalueindex(2),
        lua_upvalueindex(3));
    lua_remove(state, packageDataIndex);
    return 1;
}

int ReturnBooleanForQuestLookupByNameOrId(lua_State* state)
{
    static_cast<void>(ReturnQuestLookupByNameOrId(state));
    const bool matched = lua_istable(state, -1) != 0;
    lua_pop(state, 1);
    lua_pushboolean(state, matched ? 1 : 0);
    return 1;
}

int ReturnActorLookupById(lua_State* state)
{
    const int argumentIndex = LuaFunctionArgumentIndex(state);
    CheckOptionalIntegerArgument(state, argumentIndex);
    if (!IsLuaInteger(state, argumentIndex))
    {
        lua_pushnil(state);
        return 1;
    }

    const lua_Integer actorId = lua_tointeger(state, argumentIndex);
    lua_rawgeti(state, lua_upvalueindex(1), static_cast<int>(actorId));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
    }

    return 1;
}

// Lua errors must unwind C++ frames because RAII locals span allocating Lua calls.
void SetRecordedArgumentType(lua_State* state, const char* type)
{
    lua_pushstring(state, type);
    lua_setfield(state, -2, "type");
}

void SetRecordedArgumentNumber(lua_State* state, double value)
{
    SetRecordedArgumentType(state, "number");
    lua_pushnumber(state, value);
    lua_setfield(state, -2, "numberValue");
}

void SetRecordedArgumentActorId(lua_State* state, double value)
{
    SetRecordedArgumentType(state, "actor");
    lua_pushnumber(state, value);
    lua_setfield(state, -2, "actorId");
}

void SetRecordedArgumentItemRef(
    lua_State* state,
    double     actorId,
    double     unknown,
    double     slot,
    double     packageId)
{
    SetRecordedArgumentType(state, "itemRef");
    lua_pushnumber(state, actorId);
    lua_setfield(state, -2, "actorId");
    lua_pushnumber(state, unknown);
    lua_setfield(state, -2, "unknown");
    lua_pushnumber(state, slot);
    lua_setfield(state, -2, "slot");
    lua_pushnumber(state, packageId);
    lua_setfield(state, -2, "itemPackage");
}

void PushRecordedArgumentRecord(lua_State* state, int index);

void SetRecordedArgumentTable(lua_State* state, int tableIndex)
{
    const int absoluteTableIndex = AbsoluteIndex(state, tableIndex);
    SetRecordedArgumentType(state, "table");

    lua_newtable(state);
    const int         fieldsIndex = AbsoluteIndex(state, -1);
    const std::size_t fieldCount  = RawLength(state, absoluteTableIndex);
    for (std::size_t fieldIndex = 1; fieldIndex <= fieldCount; ++fieldIndex)
    {
        lua_rawgeti(state, absoluteTableIndex, static_cast<int>(fieldIndex));
        PushRecordedArgumentRecord(state, -1);
        lua_rawseti(state, fieldsIndex, static_cast<int>(fieldIndex));
        lua_pop(state, 1);
    }

    lua_setfield(state, -2, "fields");
}

void PushRecordedReturnedActorId(lua_State* state, int index)
{
    const int absoluteIndex = AbsoluteIndex(state, index);
    lua_newtable(state);

    if (lua_istable(state, absoluteIndex) == 0)
    {
        SetRecordedArgumentType(state, "nil");
        return;
    }

    lua_getfield(state, absoluteIndex, "actorId");
    if (IsLuaNumber(state, -1))
    {
        const double actorId = lua_tonumber(state, -1);
        lua_pop(state, 1);
        SetRecordedArgumentActorId(state, actorId);
        return;
    }

    lua_pop(state, 1);
    SetRecordedArgumentType(state, "nil");
}

void PushRecordedArgumentRecord(lua_State* state, int index)
{
    const int absoluteIndex = AbsoluteIndex(state, index);
    lua_newtable(state);

    if (lua_isnil(state, absoluteIndex) != 0)
    {
        SetRecordedArgumentType(state, "nil");
        return;
    }

    if (lua_isboolean(state, absoluteIndex) != 0)
    {
        SetRecordedArgumentType(state, "boolean");
        lua_pushboolean(state, lua_toboolean(state, absoluteIndex));
        lua_setfield(state, -2, "boolValue");
        return;
    }

    if (IsLuaNumber(state, absoluteIndex))
    {
        SetRecordedArgumentNumber(state, lua_tonumber(state, absoluteIndex));
        return;
    }

    if (IsLuaString(state, absoluteIndex))
    {
        std::size_t length = 0;
        const char* value  = lua_tolstring(state, absoluteIndex, &length);
        SetRecordedArgumentType(state, "string");
        lua_pushlstring(state, value == nullptr ? "" : value, length);
        lua_setfield(state, -2, "stringValue");
        return;
    }

    if (const std::optional<LuaHandleReference> reference =
            ReadLuaHandleReference(state, absoluteIndex))
    {
        SetRecordedArgumentType(state, "handle");
        const char* kind = LuaHandleKindName(reference->key.kind);
        lua_pushstring(state, kind);
        lua_setfield(state, -2, "handleKind");
        lua_pushinteger(state, static_cast<lua_Integer>(reference->key.kind == LuaHandleKind::Entity ? reference->key.entity.actorId : reference->key.kind == LuaHandleKind::Quest ? reference->key.quest.questId
                                                                                                                                   : reference->key.kind == LuaHandleKind::Zone    ? reference->key.zone.zoneId
                                                                                                                                                                                   : reference->key.status.statusEffectId));
        lua_setfield(state, -2, "handleId");
        auto setHandleId = [state](const char* name, std::uint64_t value)
        {
            lua_pushinteger(state, static_cast<lua_Integer>(value));
            lua_setfield(state, -2, name);
        };
        switch (reference->key.kind)
        {
            case LuaHandleKind::Entity:
                setHandleId("handleActorId", reference->key.entity.actorId);
                break;
            case LuaHandleKind::Quest:
                setHandleId("handleCharacterId", reference->key.quest.characterId);
                setHandleId("handleQuestId", reference->key.quest.questId);
                break;
            case LuaHandleKind::Zone:
                setHandleId("handleZoneId", reference->key.zone.zoneId);
                setHandleId("handleInstanceId", reference->key.zone.instanceId);
                break;
            case LuaHandleKind::Status:
                setHandleId("handleOwnerActorId", reference->key.status.ownerActorId);
                setHandleId("handleStatusEffectId", reference->key.status.statusEffectId);
                break;
        }
        lua_createtable(state, static_cast<int>(reference->path.size()), 0);
        for (std::size_t pathIndex = 0; pathIndex < reference->path.size(); ++pathIndex)
        {
            const LuaHandlePathKey& path = reference->path[pathIndex];
            if (const auto* name = std::get_if<std::string>(&path))
            {
                lua_pushlstring(state, name->data(), name->size());
            }
            else
            {
                lua_pushinteger(state, static_cast<lua_Integer>(std::get<std::int64_t>(path)));
            }
            lua_rawseti(state, -2, static_cast<int>(pathIndex + 1));
        }
        lua_setfield(state, -2, "handlePath");
        return;
    }

    if (lua_istable(state, absoluteIndex) != 0)
    {
        lua_getfield(state, absoluteIndex, "itemPackage");
        const bool   hasItemPackage = IsLuaInteger(state, -1);
        const double itemPackage    = hasItemPackage ? lua_tonumber(state, -1) : 0.0;
        lua_pop(state, 1);

        lua_getfield(state, absoluteIndex, "slot");
        const bool   hasItemSlot = IsLuaInteger(state, -1);
        const double itemSlot    = hasItemSlot ? lua_tonumber(state, -1) : 0.0;
        lua_pop(state, 1);

        if (hasItemPackage && hasItemSlot)
        {
            lua_getfield(state, absoluteIndex, "actorId");
            const double actorId = IsLuaInteger(state, -1)
                                       ? lua_tonumber(state, -1)
                                       : 0.0;
            lua_pop(state, 1);

            lua_getfield(state, absoluteIndex, "unknown");
            const double unknown = IsLuaInteger(state, -1)
                                       ? lua_tonumber(state, -1)
                                       : 0.0;
            lua_pop(state, 1);

            SetRecordedArgumentItemRef(
                state,
                actorId,
                unknown,
                itemSlot,
                itemPackage);
            return;
        }

        lua_getfield(state, absoluteIndex, "contentAreaId");
        if (IsLuaNumber(state, -1))
        {
            const double contentAreaId = lua_tonumber(state, -1);
            lua_pop(state, 1);
            SetRecordedArgumentNumber(state, contentAreaId);
            return;
        }

        lua_pop(state, 1);

        lua_getfield(state, absoluteIndex, "actorId");
        if (IsLuaNumber(state, -1))
        {
            const double actorId = lua_tonumber(state, -1);
            lua_pop(state, 1);
            SetRecordedArgumentActorId(state, actorId);
            return;
        }

        lua_pop(state, 1);

        lua_getfield(state, absoluteIndex, "statusEffectId");
        if (IsLuaNumber(state, -1))
        {
            const double statusEffectId = lua_tonumber(state, -1);
            lua_pop(state, 1);
            SetRecordedArgumentNumber(state, statusEffectId);
            return;
        }

        lua_pop(state, 1);

        SetRecordedArgumentTable(state, absoluteIndex);
        return;
    }

    SetRecordedArgumentType(state, "nil");
}

int RecordCallbackCallOnRoot(lua_State* state)
{
    const int originalTop = lua_gettop(state);

    lua_pushvalue(state, lua_upvalueindex(1));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return 0;
    }

    const int rootTableIndex = AbsoluteIndex(state, -1);
    lua_getfield(state, rootTableIndex, kRecordedCallsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, rootTableIndex, kRecordedCallsField.data());
    }

    const int         callsIndex = AbsoluteIndex(state, -1);
    const lua_Integer callIndex  = static_cast<lua_Integer>(RawLength(state, callsIndex) + 1);
    const int         firstArgumentIndex =
        originalTop >= 1 && lua_istable(state, 1) != 0 && lua_rawequal(state, 1, lua_upvalueindex(2)) != 0
            ? 2
            : 1;
    const int argumentCount = originalTop >= firstArgumentIndex
                                  ? originalTop - firstArgumentIndex + 1
                                  : 0;

    lua_newtable(state);
    lua_pushvalue(state, lua_upvalueindex(3));
    lua_setfield(state, -2, "name");

    lua_pushinteger(state, argumentCount);
    lua_setfield(state, -2, "argumentCount");

    lua_newtable(state);
    int outputIndex = 1;
    for (int argumentIndex = firstArgumentIndex; argumentIndex <= originalTop; ++argumentIndex)
    {
        PushRecordedArgumentRecord(state, argumentIndex);
        lua_rawseti(state, -2, outputIndex);
        ++outputIndex;
    }
    lua_setfield(state, -2, "arguments");

    lua_rawseti(state, callsIndex, static_cast<int>(callIndex));
    lua_pop(state, 2);
    return 0;
}

// Prepends the owner id, drops colon-self, and preserves distinct table arguments.
int RecordCallbackCallOnRootWithLeadingNumber(lua_State* state)
{
    const int originalTop = lua_gettop(state);

    lua_pushvalue(state, lua_upvalueindex(1));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return 0;
    }

    const int rootTableIndex = AbsoluteIndex(state, -1);
    lua_getfield(state, rootTableIndex, kRecordedCallsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, rootTableIndex, kRecordedCallsField.data());
    }

    const int         callsIndex = AbsoluteIndex(state, -1);
    const lua_Integer callIndex  = static_cast<lua_Integer>(RawLength(state, callsIndex) + 1);
    const int         firstArgumentIndex =
        originalTop >= 1 && lua_istable(state, 1) != 0 && lua_rawequal(state, 1, lua_upvalueindex(2)) != 0
            ? 2
            : 1;
    const int methodArgumentCount = originalTop >= firstArgumentIndex
                                        ? originalTop - firstArgumentIndex + 1
                                        : 0;

    lua_newtable(state);
    lua_pushvalue(state, lua_upvalueindex(3));
    lua_setfield(state, -2, "name");

    lua_pushinteger(state, methodArgumentCount + 1);
    lua_setfield(state, -2, "argumentCount");

    lua_newtable(state);
    int outputIndex = 1;

    // A status-effect call takes a status id first, so its routed owner is
    // typed as an actor to stay distinguishable from the status id.
    const char*            recordedNameText = lua_tostring(state, lua_upvalueindex(3));
    const std::string_view recordedName     = recordedNameText != nullptr ? recordedNameText : "";
    lua_newtable(state);
    if (recordedName == "addStatusEffect" || recordedName == "removeStatusEffect")
    {
        SetRecordedArgumentActorId(state, lua_tonumber(state, lua_upvalueindex(4)));
    }
    else
    {
        SetRecordedArgumentNumber(state, lua_tonumber(state, lua_upvalueindex(4)));
    }
    lua_rawseti(state, -2, outputIndex);
    ++outputIndex;

    for (int argumentIndex = firstArgumentIndex; argumentIndex <= originalTop; ++argumentIndex)
    {
        PushRecordedArgumentRecord(state, argumentIndex);
        lua_rawseti(state, -2, outputIndex);
        ++outputIndex;
    }
    lua_setfield(state, -2, "arguments");

    lua_rawseti(state, callsIndex, static_cast<int>(callIndex));
    lua_pop(state, 2);
    return 0;
}

int RecordCallbackCallOnRootAndAddQuestLookup(lua_State* state)
{
    const int originalTop = lua_gettop(state);
    static_cast<void>(RecordCallbackCallOnRoot(state));

    lua_pushvalue(state, lua_upvalueindex(1));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return 0;
    }

    const int rootTableIndex = AbsoluteIndex(state, -1);
    const int firstArgumentIndex =
        originalTop >= 1 && lua_istable(state, 1) != 0 && lua_rawequal(state, 1, lua_upvalueindex(2)) != 0
            ? 2
            : 1;
    if (originalTop >= firstArgumentIndex)
    {
        AddQuestLookupEntryFromArgument(
            state,
            rootTableIndex,
            lua_upvalueindex(4),
            firstArgumentIndex);
    }

    lua_pop(state, 1);
    return 0;
}

int RecordCallbackCallOnRootAndReturnTable(lua_State* state)
{
    const int originalTop = lua_gettop(state);

    lua_pushvalue(state, lua_upvalueindex(1));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushvalue(state, lua_upvalueindex(4));
        return 1;
    }

    const int rootTableIndex = AbsoluteIndex(state, -1);
    lua_getfield(state, rootTableIndex, kRecordedCallsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, rootTableIndex, kRecordedCallsField.data());
    }

    const int         callsIndex = AbsoluteIndex(state, -1);
    const lua_Integer callIndex  = static_cast<lua_Integer>(RawLength(state, callsIndex) + 1);
    const int         firstArgumentIndex =
        originalTop >= 1 && lua_istable(state, 1) != 0 && lua_rawequal(state, 1, lua_upvalueindex(2)) != 0
            ? 2
            : 1;
    const int  methodArgumentCount = originalTop >= firstArgumentIndex
                                         ? originalTop - firstArgumentIndex + 1
                                         : 0;
    const bool includeReturnedActorId =
        lua_toboolean(state, lua_upvalueindex(5)) != 0;
    const int argumentCount = methodArgumentCount + (includeReturnedActorId ? 1 : 0);

    lua_newtable(state);
    lua_pushvalue(state, lua_upvalueindex(3));
    lua_setfield(state, -2, "name");

    lua_pushinteger(state, argumentCount);
    lua_setfield(state, -2, "argumentCount");

    lua_newtable(state);
    int outputIndex = 1;
    if (includeReturnedActorId)
    {
        PushRecordedReturnedActorId(state, lua_upvalueindex(4));
        lua_rawseti(state, -2, outputIndex);
        ++outputIndex;
    }

    for (int argumentIndex = firstArgumentIndex; argumentIndex <= originalTop; ++argumentIndex)
    {
        PushRecordedArgumentRecord(state, argumentIndex);
        lua_rawseti(state, -2, outputIndex);
        ++outputIndex;
    }
    lua_setfield(state, -2, "arguments");

    lua_rawseti(state, callsIndex, static_cast<int>(callIndex));
    lua_pop(state, 2);

    lua_pushvalue(state, lua_upvalueindex(4));
    return 1;
}

void PushGeneratedActorTable(
    lua_State* state,
    double     actorId,
    int        rootTableIndex     = 0,
    int        functionTableIndex = 0)
{
    lua_newtable(state);
    const int outputTableIndex = AbsoluteIndex(state, -1);
    lua_pushnumber(state, actorId);
    lua_setfield(state, outputTableIndex, "actorId");

    if (rootTableIndex == 0 || functionTableIndex == 0 || lua_istable(state, rootTableIndex) == 0 || lua_istable(state, functionTableIndex) == 0)
    {
        return;
    }

    const std::size_t functionCount = RawLength(state, functionTableIndex);
    for (std::size_t index = 1; index <= functionCount; ++index)
    {
        lua_rawgeti(state, functionTableIndex, static_cast<int>(index));
        const std::string functionName = StackString(state, -1);
        lua_pop(state, 1);
        if (functionName.empty())
        {
            continue;
        }

        lua_pushvalue(state, rootTableIndex);
        lua_pushnumber(state, actorId);
        lua_pushlstring(state, functionName.data(), functionName.size());
        lua_pushcclosure(state, RecordCallbackCallWithLeadingNumber, 3);
        lua_setfield(state, outputTableIndex, functionName.c_str());
    }
}

int RecordCallbackCallWithLeadingNumberAndGeneratedActor(lua_State* state)
{
    const int originalTop = lua_gettop(state);

    lua_getfield(state, lua_upvalueindex(7), "count");
    lua_Integer generatedCount = 0;
    if (lua_isnumber(state, -1) != 0)
    {
        generatedCount = lua_tointeger(state, -1);
    }
    lua_pop(state, 1);
    ++generatedCount;
    lua_pushinteger(state, generatedCount);
    lua_setfield(state, lua_upvalueindex(7), "count");

    const double actorId = lua_tonumber(state, lua_upvalueindex(5)) + static_cast<double>(generatedCount);

    lua_pushvalue(state, lua_upvalueindex(1));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        PushGeneratedActorTable(state, actorId);
        return 1;
    }

    const int rootTableIndex = AbsoluteIndex(state, -1);
    lua_getfield(state, rootTableIndex, kRecordedCallsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, rootTableIndex, kRecordedCallsField.data());
    }

    const int         callsIndex = AbsoluteIndex(state, -1);
    const lua_Integer callIndex  = static_cast<lua_Integer>(RawLength(state, callsIndex) + 1);
    const int         firstArgumentIndex =
        originalTop >= 1 && lua_istable(state, 1) != 0 && lua_rawequal(state, 1, lua_upvalueindex(2)) != 0
            ? 2
            : 1;
    const int methodArgumentCount = originalTop >= firstArgumentIndex
                                        ? originalTop - firstArgumentIndex + 1
                                        : 0;

    lua_newtable(state);
    lua_pushvalue(state, lua_upvalueindex(3));
    lua_setfield(state, -2, "name");

    lua_pushinteger(state, methodArgumentCount + 2);
    lua_setfield(state, -2, "argumentCount");

    lua_newtable(state);
    int outputIndex = 1;

    lua_newtable(state);
    SetRecordedArgumentNumber(state, lua_tonumber(state, lua_upvalueindex(4)));
    lua_rawseti(state, -2, outputIndex);
    ++outputIndex;

    lua_newtable(state);
    SetRecordedArgumentActorId(state, actorId);
    lua_rawseti(state, -2, outputIndex);
    ++outputIndex;

    for (int argumentIndex = firstArgumentIndex; argumentIndex <= originalTop; ++argumentIndex)
    {
        PushRecordedArgumentRecord(state, argumentIndex);
        lua_rawseti(state, -2, outputIndex);
        ++outputIndex;
    }
    lua_setfield(state, -2, "arguments");

    lua_rawseti(state, callsIndex, static_cast<int>(callIndex));
    lua_pop(state, 1);

    PushGeneratedActorTable(state, actorId, rootTableIndex, lua_upvalueindex(6));
    lua_remove(state, rootTableIndex);
    return 1;
}

int RecordCallbackCall(lua_State* state)
{
    const int originalTop = lua_gettop(state);
    if (originalTop < 1 || lua_istable(state, 1) == 0)
    {
        return 0;
    }

    lua_getfield(state, 1, kRecordedCallsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, 1, kRecordedCallsField.data());
    }

    const int         callsIndex = AbsoluteIndex(state, -1);
    const lua_Integer callIndex  = static_cast<lua_Integer>(RawLength(state, callsIndex) + 1);

    lua_newtable(state);
    lua_pushvalue(state, lua_upvalueindex(1));
    lua_setfield(state, -2, "name");

    const int argumentCount = originalTop - 1;
    lua_pushinteger(state, argumentCount);
    lua_setfield(state, -2, "argumentCount");

    lua_newtable(state);
    int outputIndex = 1;
    for (int argumentIndex = 2; argumentIndex <= originalTop; ++argumentIndex)
    {
        PushRecordedArgumentRecord(state, argumentIndex);
        lua_rawseti(state, -2, outputIndex);
        ++outputIndex;
    }
    lua_setfield(state, -2, "arguments");

    lua_rawseti(state, callsIndex, static_cast<int>(callIndex));
    lua_pop(state, 1);
    return 0;
}

int RecordGlobalCallbackCall(lua_State* state)
{
    const int originalTop = lua_gettop(state);

    lua_getglobal(state, kGlobalRecordedCallsTable.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setglobal(state, kGlobalRecordedCallsTable.data());
    }

    const int rootTableIndex = AbsoluteIndex(state, -1);
    lua_getfield(state, rootTableIndex, kRecordedCallsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, rootTableIndex, kRecordedCallsField.data());
    }

    const int         callsIndex = AbsoluteIndex(state, -1);
    const lua_Integer callIndex  = static_cast<lua_Integer>(RawLength(state, callsIndex) + 1);
    const int         firstArgumentIndex =
        originalTop >= 1 && lua_istable(state, 1) != 0 && lua_istable(state, lua_upvalueindex(1)) != 0 && lua_rawequal(state, 1, lua_upvalueindex(1)) != 0
            ? 2
            : 1;
    const int argumentCount = originalTop >= firstArgumentIndex
                                  ? originalTop - firstArgumentIndex + 1
                                  : 0;

    lua_newtable(state);
    lua_pushvalue(state, lua_upvalueindex(2));
    lua_setfield(state, -2, "name");

    lua_pushinteger(state, argumentCount);
    lua_setfield(state, -2, "argumentCount");

    lua_newtable(state);
    int outputIndex = 1;
    for (int argumentIndex = firstArgumentIndex; argumentIndex <= originalTop; ++argumentIndex)
    {
        PushRecordedArgumentRecord(state, argumentIndex);
        lua_rawseti(state, -2, outputIndex);
        ++outputIndex;
    }
    lua_setfield(state, -2, "arguments");

    lua_rawseti(state, callsIndex, static_cast<int>(callIndex));
    lua_pop(state, 2);
    return 0;
}

int RecordGlobalCallbackCallWithLeadingNumber(lua_State* state)
{
    const int originalTop = lua_gettop(state);

    lua_getglobal(state, kGlobalRecordedCallsTable.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setglobal(state, kGlobalRecordedCallsTable.data());
    }

    const int rootTableIndex = AbsoluteIndex(state, -1);
    lua_getfield(state, rootTableIndex, kRecordedCallsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, rootTableIndex, kRecordedCallsField.data());
    }

    const int         callsIndex = AbsoluteIndex(state, -1);
    const lua_Integer callIndex  = static_cast<lua_Integer>(RawLength(state, callsIndex) + 1);
    const int         firstArgumentIndex =
        originalTop >= 1 && lua_istable(state, 1) != 0 && lua_istable(state, lua_upvalueindex(1)) != 0 && lua_rawequal(state, 1, lua_upvalueindex(1)) != 0
            ? 2
            : 1;
    const int methodArgumentCount = originalTop >= firstArgumentIndex
                                        ? originalTop - firstArgumentIndex + 1
                                        : 0;

    lua_newtable(state);
    lua_pushvalue(state, lua_upvalueindex(3));
    lua_setfield(state, -2, "name");

    lua_pushinteger(state, methodArgumentCount + 1);
    lua_setfield(state, -2, "argumentCount");

    lua_newtable(state);
    int outputIndex = 1;

    lua_newtable(state);
    SetRecordedArgumentNumber(state, lua_tonumber(state, lua_upvalueindex(2)));
    lua_rawseti(state, -2, outputIndex);
    ++outputIndex;

    for (int argumentIndex = firstArgumentIndex; argumentIndex <= originalTop; ++argumentIndex)
    {
        PushRecordedArgumentRecord(state, argumentIndex);
        lua_rawseti(state, -2, outputIndex);
        ++outputIndex;
    }
    lua_setfield(state, -2, "arguments");

    lua_rawseti(state, callsIndex, static_cast<int>(callIndex));
    lua_pop(state, 2);
    return 0;
}

int RecordGlobalCallbackCallAndReturnActorLookupByNumberArgument(lua_State* state)
{
    const int originalTop = lua_gettop(state);

    lua_getglobal(state, kGlobalRecordedCallsTable.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setglobal(state, kGlobalRecordedCallsTable.data());
    }

    const int rootTableIndex = AbsoluteIndex(state, -1);
    lua_getfield(state, rootTableIndex, kRecordedCallsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, rootTableIndex, kRecordedCallsField.data());
    }

    const int         callsIndex = AbsoluteIndex(state, -1);
    const lua_Integer callIndex  = static_cast<lua_Integer>(RawLength(state, callsIndex) + 1);
    const int         firstArgumentIndex =
        originalTop >= 1 && lua_istable(state, 1) != 0 && lua_istable(state, lua_upvalueindex(1)) != 0 && lua_rawequal(state, 1, lua_upvalueindex(1)) != 0
            ? 2
            : 1;
    const int argumentCount = originalTop >= firstArgumentIndex
                                  ? originalTop - firstArgumentIndex + 1
                                  : 0;

    lua_newtable(state);
    lua_pushvalue(state, lua_upvalueindex(2));
    lua_setfield(state, -2, "name");

    lua_pushinteger(state, argumentCount);
    lua_setfield(state, -2, "argumentCount");

    lua_newtable(state);
    int outputIndex = 1;
    for (int argumentIndex = firstArgumentIndex;
         argumentIndex <= originalTop;
         ++argumentIndex)
    {
        PushRecordedArgumentRecord(state, argumentIndex);
        lua_rawseti(state, -2, outputIndex);
        ++outputIndex;
    }
    lua_setfield(state, -2, "arguments");

    lua_rawseti(state, callsIndex, static_cast<int>(callIndex));
    lua_pop(state, 2);

    if (originalTop < firstArgumentIndex || !IsLuaInteger(state, firstArgumentIndex))
    {
        lua_pushnil(state);
        return 1;
    }

    const lua_Integer lookupKey = lua_tointeger(state, firstArgumentIndex);
    lua_rawgeti(state, lua_upvalueindex(3), static_cast<int>(lookupKey));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_pushnil(state);
    }

    return 1;
}

int RecordCallbackCallWithLeadingNumber(lua_State* state)
{
    const int originalTop = lua_gettop(state);

    lua_pushvalue(state, lua_upvalueindex(1));
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return 0;
    }

    const int rootTableIndex = AbsoluteIndex(state, -1);
    lua_getfield(state, rootTableIndex, kRecordedCallsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, rootTableIndex, kRecordedCallsField.data());
    }

    const int         callsIndex = AbsoluteIndex(state, -1);
    const lua_Integer callIndex  = static_cast<lua_Integer>(RawLength(state, callsIndex) + 1);
    const int         firstArgumentIndex =
        originalTop >= 1 && lua_istable(state, 1) != 0 ? 2 : 1;
    const int methodArgumentCount = originalTop >= firstArgumentIndex
                                        ? originalTop - firstArgumentIndex + 1
                                        : 0;

    lua_newtable(state);
    lua_pushvalue(state, lua_upvalueindex(3));
    lua_setfield(state, -2, "name");

    lua_pushinteger(state, methodArgumentCount + 1);
    lua_setfield(state, -2, "argumentCount");

    lua_newtable(state);
    int outputIndex = 1;

    lua_newtable(state);
    SetRecordedArgumentNumber(state, lua_tonumber(state, lua_upvalueindex(2)));
    lua_rawseti(state, -2, outputIndex);
    ++outputIndex;

    for (int argumentIndex = firstArgumentIndex; argumentIndex <= originalTop; ++argumentIndex)
    {
        PushRecordedArgumentRecord(state, argumentIndex);
        lua_rawseti(state, -2, outputIndex);
        ++outputIndex;
    }
    lua_setfield(state, -2, "arguments");

    lua_rawseti(state, callsIndex, static_cast<int>(callIndex));
    lua_pop(state, 2);
    return 0;
}

void PushNumberArgumentSet(lua_State* state, const std::vector<std::int32_t>& values)
{
    lua_newtable(state);
    for (std::int32_t value : values)
    {
        lua_pushboolean(state, 1);
        lua_rawseti(state, -2, value);
    }
}

void PushNumberArgumentMap(lua_State* state, const std::vector<std::int32_t>& values)
{
    lua_newtable(state);
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        lua_pushinteger(state, values[index]);
        lua_rawseti(state, -2, static_cast<int>(index));
    }
}

void PushStringNumberArgumentMap(
    lua_State*                                         state,
    const std::vector<std::pair<std::string, double>>& values)
{
    lua_newtable(state);
    for (const auto& [key, value] : values)
    {
        lua_pushnumber(state, value);
        lua_setfield(state, -2, key.c_str());
    }
}

void PushStringTable(lua_State* state, const std::vector<std::string>& values)
{
    lua_newtable(state);
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        lua_pushlstring(state, values[index].data(), values[index].size());
        lua_rawseti(state, -2, static_cast<int>(index + 1));
    }
}

void PushCallbackTable(
    lua_State*                                   state,
    const std::vector<LuaCallbackTableField>&    fields,
    const std::vector<LuaCallbackTableFunction>& functions,
    int                                          rootTableIndex = 0);

void PushCallbackTableFieldValue(
    lua_State*                   state,
    const LuaCallbackTableField& field,
    int                          rootTableIndex)
{
    if (field.type == LuaCallbackArgumentType::Table)
    {
        PushCallbackTable(state, field.tableFields, field.tableFunctions, rootTableIndex);
        return;
    }

    if (field.type == LuaCallbackArgumentType::Handle)
    {
        lua_getfield(state, LUA_REGISTRYINDEX, "bahamut.lua.handle.runtime");
        auto* runtime = lua_islightuserdata(state, -1) != 0
                            ? static_cast<LuaHandleRuntime*>(lua_touserdata(state, -1))
                            : nullptr;
        lua_pop(state, 1);
        PushLuaHandleReference(
            state,
            LuaHandleReference{ field.handleKey, field.handlePath },
            runtime != nullptr ? runtime->ActiveResolverSlot() : nullptr);
        return;
    }

    PushScalarCallbackValue(
        state,
        field.type,
        field.boolValue,
        field.numberValue,
        field.stringValue);
}

void PushCallbackTableFunctionReturn(
    lua_State*                      state,
    const LuaCallbackTableFunction& function,
    int                             rootTableIndex)
{
    if (function.returnType == LuaCallbackArgumentType::Table)
    {
        PushCallbackTable(
            state,
            function.tableFields,
            function.tableFunctions,
            rootTableIndex);
        return;
    }

    PushScalarCallbackValue(
        state,
        function.returnType,
        function.boolValue,
        function.numberValue,
        function.stringValue);
}

void PushCallbackTableFunction(
    lua_State*                      state,
    const LuaCallbackTableFunction& function,
    int                             rootTableIndex  = 0,
    int                             ownerTableIndex = 0)
{
    if (function.mode == LuaCallbackTableFunctionMode::HandleResolverCall)
    {
        lua_pushlstring(state, function.name.data(), function.name.size());
        if (ownerTableIndex != 0)
        {
            lua_pushvalue(state, ownerTableIndex);
        }
        else if (rootTableIndex != 0)
        {
            lua_pushvalue(state, rootTableIndex);
        }
        else
        {
            lua_pushnil(state);
        }
        lua_pushcclosure(state, [](lua_State* luaState) -> int
                         {
                             const char* name = lua_tostring(luaState, lua_upvalueindex(1));
                             lua_getfield(luaState, LUA_REGISTRYINDEX, "bahamut.lua.handle.runtime");
                             auto* runtime = lua_islightuserdata(luaState, -1) != 0
                                                 ? static_cast<LuaHandleRuntime*>(lua_touserdata(luaState, -1))
                                                 : nullptr;
                             lua_pop(luaState, 1);
                             if (runtime == nullptr)
                             {
                                 lua_pushnil(luaState);
                                 return 1;
                             }
                             const std::shared_ptr<LuaHandleResolverSlot> activeSlot =
                                 runtime->ActiveResolverSlot();
                             const std::shared_ptr<const LuaHandleResolver> resolver = activeSlot
                                                                                           ? activeSlot->Resolver()
                                                                                           : runtime->Resolver();
                             if (!resolver)
                             {
                                 lua_pushnil(luaState);
                                 return 1;
                             }
                             std::vector<LuaHandleValue> arguments;
                             const int                   first = (lua_gettop(luaState) > 0 &&
                                                                  !lua_isnil(luaState, lua_upvalueindex(2)) &&
                                                                  lua_rawequal(luaState, 1, lua_upvalueindex(2)))
                                                                     ? 2
                                                                     : 1;
                             for (int index = first; index <= lua_gettop(luaState); ++index)
                             {
                                 arguments.push_back(ReadLuaHandleValue(luaState, index));
                             }
                             const auto result = resolver->CallGlobalMethod(
                                 name != nullptr ? name : "", arguments);
                             if (!result.has_value())
                             {
                                 lua_pushnil(luaState);
                                 return 1;
                             }
                             // Global callbacks currently return immutable scalar/table
                             // values. Returns that carry identity should use HandleReference.
                             if (const auto* reference = std::get_if<LuaHandleReference>(&result->value))
                             {
                                 PushLuaHandleReference(luaState, *reference, activeSlot);
                                 return 1;
                             }
                             PushLuaHandleValue(luaState, *result, activeSlot);
                             return 1;
                         },
                         2);
        return;
    }
    if (function.mode == LuaCallbackTableFunctionMode::BooleanForNumberArgumentSet)
    {
        PushNumberArgumentSet(state, function.numberArgumentSet);
        lua_pushcclosure(state, ReturnBooleanForNumberArgumentSet, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::NumberForNumberArgumentMap)
    {
        PushNumberArgumentMap(state, function.numberArgumentSet);
        lua_pushcclosure(state, ReturnNumberForNumberArgumentMap, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::NumberForStringArgumentMap)
    {
        PushStringNumberArgumentMap(state, function.stringNumberArgumentMap);
        lua_pushcclosure(state, ReturnNumberForStringArgumentMap, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecordCall)
    {
        if (rootTableIndex != 0)
        {
            lua_pushvalue(state, rootTableIndex);
            lua_pushvalue(state, ownerTableIndex);
            lua_pushlstring(state, function.name.data(), function.name.size());
            lua_pushcclosure(state, RecordCallbackCallOnRoot, 3);
            return;
        }

        lua_pushlstring(state, function.name.data(), function.name.size());
        lua_pushcclosure(state, RecordCallbackCall, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecordCallAndAddQuestLookup)
    {
        if (rootTableIndex != 0)
        {
            lua_pushvalue(state, rootTableIndex);
        }
        else
        {
            lua_pushnil(state);
        }

        if (ownerTableIndex != 0)
        {
            lua_pushvalue(state, ownerTableIndex);
        }
        else
        {
            lua_pushnil(state);
        }

        lua_pushlstring(state, function.name.data(), function.name.size());
        PushQuestLookupTable(state, function.questLookupEntries);
        lua_pushcclosure(state, RecordCallbackCallOnRootAndAddQuestLookup, 4);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecordCallWithLeadingNumber)
    {
        if (rootTableIndex != 0)
        {
            lua_pushvalue(state, rootTableIndex);
            lua_pushnumber(state, function.leadingNumber);
            lua_pushlstring(state, function.name.data(), function.name.size());
            lua_pushcclosure(state, RecordCallbackCallWithLeadingNumber, 3);
            return;
        }

        lua_pushlstring(state, function.name.data(), function.name.size());
        lua_pushcclosure(state, RecordCallbackCall, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecordCallWithOwnerActorId)
    {
        if (rootTableIndex != 0)
        {
            lua_pushvalue(state, rootTableIndex);
            lua_pushvalue(state, ownerTableIndex);
            lua_pushlstring(state, function.name.data(), function.name.size());
            lua_pushnumber(state, function.leadingNumber);
            lua_pushcclosure(state, RecordCallbackCallOnRootWithLeadingNumber, 4);
            return;
        }

        lua_pushlstring(state, function.name.data(), function.name.size());
        lua_pushcclosure(state, RecordCallbackCall, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecordCallWithLeadingNumberReturnGeneratedActor)
    {
        if (rootTableIndex != 0)
        {
            lua_pushvalue(state, rootTableIndex);
        }
        else
        {
            lua_pushnil(state);
        }

        if (ownerTableIndex != 0)
        {
            lua_pushvalue(state, ownerTableIndex);
        }
        else
        {
            lua_pushnil(state);
        }

        lua_pushlstring(state, function.name.data(), function.name.size());
        lua_pushnumber(state, function.leadingNumber);
        lua_pushnumber(state, function.numberValue);
        PushStringTable(state, function.recordCallTableFunctionNames);
        lua_newtable(state);
        lua_pushinteger(state, 0);
        lua_setfield(state, -2, "count");
        lua_pushcclosure(state, RecordCallbackCallWithLeadingNumberAndGeneratedActor, 7);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecordGlobalCallReturnActorLookupByNumberArgument)
    {
        if (ownerTableIndex != 0)
        {
            lua_pushvalue(state, ownerTableIndex);
        }
        else
        {
            lua_pushnil(state);
        }

        lua_pushlstring(state, function.name.data(), function.name.size());
        PushActorLookupTableByLookupKey(state, function.actorLookupEntries);
        lua_pushcclosure(
            state,
            RecordGlobalCallbackCallAndReturnActorLookupByNumberArgument,
            3);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecordCallReturnTable)
    {
        if (rootTableIndex != 0)
        {
            lua_pushvalue(state, rootTableIndex);
        }
        else
        {
            lua_pushnil(state);
        }

        if (ownerTableIndex != 0)
        {
            lua_pushvalue(state, ownerTableIndex);
        }
        else
        {
            lua_pushnil(state);
        }
        lua_pushlstring(state, function.name.data(), function.name.size());
        PushCallbackTable(
            state,
            function.tableFields,
            function.tableFunctions,
            rootTableIndex);
        lua_pushboolean(state, function.recordReturnedActorId ? 1 : 0);
        lua_pushcclosure(state, RecordCallbackCallOnRootAndReturnTable, 5);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecordGlobalCall)
    {
        if (ownerTableIndex != 0)
        {
            lua_pushvalue(state, ownerTableIndex);
        }
        else
        {
            lua_pushnil(state);
        }

        lua_pushlstring(state, function.name.data(), function.name.size());
        lua_pushcclosure(state, RecordGlobalCallbackCall, 2);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecordGlobalCallWithLeadingNumber)
    {
        if (ownerTableIndex != 0)
        {
            lua_pushvalue(state, ownerTableIndex);
        }
        else
        {
            lua_pushnil(state);
        }

        lua_pushnumber(state, function.leadingNumber);
        lua_pushlstring(state, function.name.data(), function.name.size());
        lua_pushcclosure(state, RecordGlobalCallbackCallWithLeadingNumber, 3);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::ItemPackageLookupById)
    {
        PushItemPackageLookupTable(state, function.itemPackageLookupEntries);
        PushStringTable(state, function.recordCallTableFunctionNames);
        PushItemLookupTable(state, function.itemEntries);
        lua_pushcclosure(state, ReturnItemPackageLookupById, 3);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::ActorLookupByName)
    {
        PushActorLookupTable(state, function.actorLookupEntries, true);
        lua_pushcclosure(state, ReturnActorLookupByName, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::ActorLookupById)
    {
        PushActorLookupTable(state, function.actorLookupEntries, false);
        lua_pushcclosure(state, ReturnActorLookupById, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::ActorLookupByLookupKey)
    {
        PushActorLookupTableByLookupKey(state, function.actorLookupEntries);
        lua_pushcclosure(state, ReturnActorLookupById, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::BooleanForQuestLookupByNameOrId)
    {
        PushQuestLookupTable(state, function.questLookupEntries);
        lua_pushcclosure(state, ReturnBooleanForQuestLookupByNameOrId, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::QuestLookupByNameOrId)
    {
        PushQuestLookupTable(state, function.questLookupEntries);
        lua_pushcclosure(state, ReturnQuestLookupByNameOrId, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::ItemLookupById)
    {
        PushItemLookupTable(state, function.itemEntries);
        lua_pushcclosure(state, ReturnItemLookupById, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::GuildleveLookupById)
    {
        PushGuildleveLookupTable(state, function.guildleveEntries);
        lua_pushcclosure(state, ReturnGuildleveLookupById, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::StatusEffectLookupById)
    {
        PushStatusEffectLookupTable(state, function.statusEffectLookupEntries);
        lua_pushcclosure(state, ReturnStatusEffectLookupById, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecipeLookupById)
    {
        PushRecipeLookupTableById(state, function.recipeEntries);
        lua_pushcclosure(state, ReturnRecipeLookupById, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecipeLookupByMats)
    {
        PushRecipeLookupTableByMats(state, function.recipeEntries);
        lua_pushcclosure(state, ReturnRecipeLookupByMats, 1);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecipeToMatIdTable)
    {
        lua_pushcclosure(state, ReturnRecipeGetMaterials, 0);
        return;
    }

    if (function.mode == LuaCallbackTableFunctionMode::RecipesToItemIdTable)
    {
        lua_pushcclosure(state, ReturnRecipesToItemIdTable, 0);
        return;
    }

    PushCallbackTableFunctionReturn(state, function, rootTableIndex);
    lua_pushcclosure(state, ReturnFirstUpvalue, 1);
}

void PushCallbackTable(
    lua_State*                                   state,
    const std::vector<LuaCallbackTableField>&    fields,
    const std::vector<LuaCallbackTableFunction>& functions,
    int                                          rootTableIndex)
{
    lua_newtable(state);
    const int tableIndex = AbsoluteIndex(state, -1);
    const int effectiveRootTableIndex =
        rootTableIndex == 0 ? tableIndex : rootTableIndex;
    for (const LuaCallbackTableField& field : fields)
    {
        PushCallbackTableFieldValue(state, field, effectiveRootTableIndex);
        if (field.key == LuaCallbackTableFieldKey::Integer)
        {
            lua_rawseti(state, -2, field.integerKey);
            continue;
        }

        lua_setfield(state, -2, field.name.c_str());
    }

    for (const LuaCallbackTableFunction& function : functions)
    {
        PushCallbackTableFunction(
            state,
            function,
            effectiveRootTableIndex,
            tableIndex);
        lua_setfield(state, -2, function.name.c_str());
    }
}

void PushCallbackArgument(
    lua_State*                 state,
    const LuaCallbackArgument& argument,
    int                        callbackRootTableIndex = 0)
{
    if (argument.type == LuaCallbackArgumentType::Handle)
    {
        if (argument.handlePath.empty())
        {
            PushLuaHandle(state, argument.handleKey, argument.handleResolverSlot);
        }
        else
        {
            PushLuaHandleReference(
                state,
                LuaHandleReference{ argument.handleKey, argument.handlePath },
                argument.handleResolverSlot);
        }
        return;
    }
    if (argument.type == LuaCallbackArgumentType::Table)
    {
        PushCallbackTable(
            state,
            argument.tableFields,
            argument.tableFunctions,
            callbackRootTableIndex);
        if (argument.installVarAccessors)
        {
            // Player variable mutators record on the player argument.
            InstallVarAccessors(
                state,
                -1,
                argument.varAccessorCharacterVars,
                argument.varAccessorLocalVars);
        }
        if (argument.installCompletedQuestAccessors)
        {
            // Completed quest operations record on the player argument.
            InstallCompletedQuestAccessors(
                state,
                -1,
                argument.completedQuestAccessorSeed);
        }
        return;
    }

    if (argument.type == LuaCallbackArgumentType::ItemRef)
    {
        lua_newtable(state);
        lua_pushnumber(state, static_cast<lua_Number>(argument.actorId));
        lua_setfield(state, -2, "actorId");
        lua_pushnumber(state, static_cast<lua_Number>(argument.itemRefUnknown));
        lua_setfield(state, -2, "unknown");
        lua_pushnumber(state, static_cast<lua_Number>(argument.itemRefSlot));
        lua_setfield(state, -2, "slot");
        lua_pushnumber(state, static_cast<lua_Number>(argument.itemRefPackageId));
        lua_setfield(state, -2, "itemPackage");
        return;
    }

    PushScalarCallbackValue(
        state,
        argument.type,
        argument.boolValue,
        argument.numberValue,
        argument.stringValue);
}

[[nodiscard]] LuaCallbackArgument ReadCallbackValue(lua_State* state, int index)
{
    if (const std::optional<LuaHandleReference> reference = ReadLuaHandleReference(state, index))
    {
        LuaCallbackArgument result = LuaCallbackArgument::Handle(reference->key);
        result.handlePath          = reference->path;
        return result;
    }

    if (lua_isnil(state, index) != 0)
    {
        return LuaCallbackArgument::Nil();
    }

    if (lua_isboolean(state, index) != 0)
    {
        return LuaCallbackArgument::Boolean(lua_toboolean(state, index) != 0);
    }

    if (IsLuaNumber(state, index))
    {
        return LuaCallbackArgument::Number(lua_tonumber(state, index));
    }

    if (IsLuaString(state, index))
    {
        return LuaCallbackArgument::String(StackString(state, index));
    }

    return LuaCallbackArgument::Nil();
}

[[nodiscard]] LuaCallbackArgument ReadRecordedArgument(lua_State* state, int index)
{
    const int absoluteIndex = AbsoluteIndex(state, index);
    if (lua_istable(state, absoluteIndex) == 0)
    {
        return LuaCallbackArgument::Nil();
    }

    lua_getfield(state, absoluteIndex, "type");
    const std::string type = StackString(state, -1);
    lua_pop(state, 1);

    if (type == "boolean")
    {
        lua_getfield(state, absoluteIndex, "boolValue");
        const bool value = lua_toboolean(state, -1) != 0;
        lua_pop(state, 1);
        return LuaCallbackArgument::Boolean(value);
    }

    if (type == "number")
    {
        lua_getfield(state, absoluteIndex, "numberValue");
        if (!IsLuaNumber(state, -1))
        {
            lua_pop(state, 1);
            return LuaCallbackArgument::Nil();
        }

        const double value = lua_tonumber(state, -1);
        lua_pop(state, 1);
        return LuaCallbackArgument::Number(value);
    }

    if (type == "string")
    {
        lua_getfield(state, absoluteIndex, "stringValue");
        std::string value = StackString(state, -1);
        lua_pop(state, 1);
        return LuaCallbackArgument::String(std::move(value));
    }

    if (type == "handle")
    {
        auto readInteger = [state, absoluteIndex](const char* name, std::uint64_t fallback)
        {
            lua_getfield(state, absoluteIndex, name);
            const std::uint64_t value = lua_isnumber(state, -1) != 0
                                            ? static_cast<std::uint64_t>(lua_tointeger(state, -1))
                                            : fallback;
            lua_pop(state, 1);
            return value;
        };

        lua_getfield(state, absoluteIndex, "handleKind");
        const std::string kind = StackString(state, -1);
        lua_pop(state, 1);
        const std::uint64_t handleId = readInteger("handleId", 0);
        LuaHandleKey        key;
        if (kind == "entity")
        {
            key = LuaHandleKey::Entity(
                LuaEntityKey{ readInteger("handleActorId", handleId) });
        }
        else if (kind == "quest")
        {
            key = LuaHandleKey::Quest(LuaQuestKey{
                readInteger("handleCharacterId", 0),
                readInteger("handleQuestId", handleId) });
        }
        else if (kind == "zone")
        {
            key = LuaHandleKey::Zone(LuaZoneKey{
                readInteger("handleZoneId", handleId),
                readInteger("handleInstanceId", 0) });
        }
        else if (kind == "status")
        {
            key = LuaHandleKey::Status(LuaStatusKey{
                readInteger("handleOwnerActorId", 0),
                readInteger("handleStatusEffectId", handleId) });
        }
        else
        {
            return LuaCallbackArgument::Nil();
        }

        LuaCallbackArgument result = LuaCallbackArgument::Handle(key);
        lua_getfield(state, absoluteIndex, "handlePath");
        if (lua_istable(state, -1) != 0)
        {
            const int         pathIndex = AbsoluteIndex(state, -1);
            const std::size_t pathCount = RawLength(state, pathIndex);
            result.handlePath.reserve(pathCount);
            for (std::size_t pathElement = 1; pathElement <= pathCount; ++pathElement)
            {
                lua_rawgeti(state, pathIndex, static_cast<int>(pathElement));
                if (lua_type(state, -1) == LUA_TSTRING)
                {
                    result.handlePath.emplace_back(StackString(state, -1));
                }
                else if (lua_type(state, -1) == LUA_TNUMBER)
                {
                    const lua_Number value = lua_tonumber(state, -1);
                    if (std::isfinite(value) && std::floor(value) == value)
                    {
                        result.handlePath.emplace_back(static_cast<std::int64_t>(value));
                    }
                }
                lua_pop(state, 1);
            }
        }
        lua_pop(state, 1);
        return result;
    }

    if (type == "actor")
    {
        lua_getfield(state, absoluteIndex, "actorId");
        if (!IsLuaInteger(state, -1))
        {
            lua_pop(state, 1);
            return LuaCallbackArgument::Nil();
        }

        const std::uint32_t actorId =
            static_cast<std::uint32_t>(lua_tointeger(state, -1));
        lua_pop(state, 1);
        return LuaCallbackArgument::ActorId(actorId);
    }

    if (type == "itemRef")
    {
        lua_getfield(state, absoluteIndex, "actorId");
        const std::uint32_t actorId = IsLuaInteger(state, -1)
                                          ? static_cast<std::uint32_t>(lua_tointeger(state, -1))
                                          : 0;
        lua_pop(state, 1);

        lua_getfield(state, absoluteIndex, "unknown");
        const std::uint8_t unknown = IsLuaInteger(state, -1)
                                         ? static_cast<std::uint8_t>(lua_tointeger(state, -1))
                                         : 0;
        lua_pop(state, 1);

        lua_getfield(state, absoluteIndex, "slot");
        if (!IsLuaInteger(state, -1))
        {
            lua_pop(state, 1);
            return LuaCallbackArgument::Nil();
        }

        const std::uint8_t slot =
            static_cast<std::uint8_t>(lua_tointeger(state, -1));
        lua_pop(state, 1);

        lua_getfield(state, absoluteIndex, "itemPackage");
        if (!IsLuaInteger(state, -1))
        {
            lua_pop(state, 1);
            return LuaCallbackArgument::Nil();
        }

        const std::uint8_t packageId =
            static_cast<std::uint8_t>(lua_tointeger(state, -1));
        lua_pop(state, 1);
        return LuaCallbackArgument::ItemRef(actorId, unknown, slot, packageId);
    }

    if (type == "table")
    {
        std::vector<LuaCallbackTableField> fields;
        lua_getfield(state, absoluteIndex, "fields");
        if (lua_istable(state, -1) != 0)
        {
            const int         fieldsIndex = AbsoluteIndex(state, -1);
            const std::size_t fieldCount  = RawLength(state, fieldsIndex);
            fields.reserve(fieldCount);
            for (std::size_t fieldIndex = 1; fieldIndex <= fieldCount; ++fieldIndex)
            {
                lua_rawgeti(state, fieldsIndex, static_cast<int>(fieldIndex));
                LuaCallbackArgument value = ReadRecordedArgument(state, -1);
                lua_pop(state, 1);

                LuaCallbackTableField field;
                field.key            = LuaCallbackTableFieldKey::Integer;
                field.integerKey     = static_cast<std::int32_t>(fieldIndex);
                field.type           = value.type;
                field.boolValue      = value.boolValue;
                field.numberValue    = value.numberValue;
                field.stringValue    = std::move(value.stringValue);
                field.handleKey      = value.handleKey;
                field.handlePath     = std::move(value.handlePath);
                field.tableFields    = std::move(value.tableFields);
                field.tableFunctions = std::move(value.tableFunctions);
                fields.push_back(std::move(field));
            }
        }
        lua_pop(state, 1);

        return LuaCallbackArgument::Table(std::move(fields), {});
    }

    return LuaCallbackArgument::Nil();
}

[[nodiscard]] std::vector<LuaCallbackTableRecordedCall> ReadRecordedCalls(
    lua_State* state,
    int        tableIndex)
{
    std::vector<LuaCallbackTableRecordedCall> calls;
    const int                                 absoluteTableIndex = AbsoluteIndex(state, tableIndex);

    lua_getfield(state, absoluteTableIndex, kRecordedCallsField.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return calls;
    }

    const int         callsIndex = AbsoluteIndex(state, -1);
    const std::size_t callCount  = RawLength(state, callsIndex);
    calls.reserve(callCount);
    for (std::size_t callIndex = 1; callIndex <= callCount; ++callIndex)
    {
        lua_rawgeti(state, callsIndex, static_cast<int>(callIndex));
        if (lua_istable(state, -1) == 0)
        {
            lua_pop(state, 1);
            continue;
        }

        const int                    callTableIndex = AbsoluteIndex(state, -1);
        LuaCallbackTableRecordedCall call;
        lua_getfield(state, callTableIndex, "name");
        call.name = StackString(state, -1);
        lua_pop(state, 1);

        lua_getfield(state, callTableIndex, "argumentCount");
        const int argumentCount = lua_isnumber(state, -1) != 0
                                      ? static_cast<int>(lua_tointeger(state, -1))
                                      : 0;
        lua_pop(state, 1);

        lua_getfield(state, callTableIndex, "arguments");
        if (lua_istable(state, -1) != 0 && argumentCount > 0)
        {
            const int argumentsIndex = AbsoluteIndex(state, -1);
            call.arguments.reserve(static_cast<std::size_t>(argumentCount));
            for (int argumentIndex = 1; argumentIndex <= argumentCount; ++argumentIndex)
            {
                lua_rawgeti(state, argumentsIndex, argumentIndex);
                call.arguments.push_back(ReadRecordedArgument(state, -1));
                lua_pop(state, 1);
            }
        }
        lua_pop(state, 1);

        calls.push_back(std::move(call));
        lua_pop(state, 1);
    }

    lua_pop(state, 1);
    return calls;
}

void ClearGlobalRecordedCalls(lua_State* state)
{
    lua_newtable(state);
    lua_setglobal(state, kGlobalRecordedCallsTable.data());
}

void ClearRecordedCalls(lua_State* state, int tableIndex)
{
    const int absoluteTableIndex = AbsoluteIndex(state, tableIndex);
    lua_newtable(state);
    lua_setfield(state, absoluteTableIndex, kRecordedCallsField.data());
}

[[nodiscard]] std::vector<LuaCallbackTableRecordedCall> ReadGlobalRecordedCalls(
    lua_State* state)
{
    lua_getglobal(state, kGlobalRecordedCallsTable.data());
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return {};
    }

    std::vector<LuaCallbackTableRecordedCall> calls = ReadRecordedCalls(state, -1);
    lua_pop(state, 1);
    return calls;
}

[[nodiscard]] std::vector<LuaCallbackTableRecordedCall> ReadAndClearRecordedCalls(
    lua_State* state,
    int        tableIndex)
{
    std::vector<LuaCallbackTableRecordedCall> calls = ReadRecordedCalls(state, tableIndex);
    ClearRecordedCalls(state, tableIndex);
    return calls;
}

[[nodiscard]] std::vector<LuaCallbackTableRecordedCall> ReadAndClearGlobalRecordedCalls(
    lua_State* state)
{
    std::vector<LuaCallbackTableRecordedCall> calls = ReadGlobalRecordedCalls(state);
    ClearGlobalRecordedCalls(state);
    return calls;
}

[[nodiscard]] LuaCoroutineResult MakeCoroutineFailure(
    LuaHostError error,
    std::string  message)
{
    LuaCoroutineResult result;
    result.error   = error;
    result.message = std::move(message);
    return result;
}

[[nodiscard]] LuaCoroutineResult ReadCoroutineYield(lua_State* thread, int status)
{
    if (status != LUA_YIELD)
    {
        if (status == 0)
        {
            return MakeCoroutineFailure(
                LuaHostError::CoroutineFailed,
                "Lua coroutine completed without yielding");
        }

        return MakeCoroutineFailure(LuaHostError::CoroutineFailed, StackString(thread, -1));
    }

    const int resultCount = lua_gettop(thread);
    if (resultCount < 1)
    {
        return MakeCoroutineFailure(
            LuaHostError::InvalidWaitReason,
            "Lua coroutine yielded without wait reason");
    }

    std::optional<LuaWaitReason> waitReason = ParseLuaWaitReason(StackString(thread, 1));
    if (!waitReason.has_value())
    {
        return MakeCoroutineFailure(
            LuaHostError::InvalidWaitReason,
            "Lua coroutine yielded unknown wait reason");
    }

    LuaCoroutineResult result;
    result.waitReason = waitReason;

    if (resultCount >= 2)
    {
        if (IsLuaNumber(thread, 2))
        {
            result.numberValue = lua_tonumber(thread, 2);
        }
        else if (IsLuaString(thread, 2))
        {
            result.stringValue = StackString(thread, 2);
        }
        else if (lua_istable(thread, 2) != 0)
        {
            lua_getfield(thread, 2, "actorId");
            if (IsLuaInteger(thread, -1))
            {
                result.actorIdValue =
                    static_cast<std::uint32_t>(lua_tointeger(thread, -1));
            }
            lua_pop(thread, 1);

            lua_getfield(thread, 2, "signal");
            if (IsLuaString(thread, -1))
            {
                result.stringValue = StackString(thread, -1);
            }
            lua_pop(thread, 1);

            lua_getfield(thread, 2, "alternateSignal");
            if (IsLuaString(thread, -1))
            {
                result.alternateStringValue = StackString(thread, -1);
            }
            lua_pop(thread, 1);
        }
        else if (const std::optional<LuaHandleReference> handle =
                     ReadLuaHandleReference(thread, 2);
                 handle.has_value() && handle->key.kind == LuaHandleKind::Entity)
        {
            result.actorIdValue = static_cast<std::uint32_t>(handle->key.entity.actorId);
        }
    }

    return result;
}

[[nodiscard]] LuaCoroutineResult ReadCoroutineResume(lua_State* thread, int status)
{
    if (status == 0)
    {
        LuaCoroutineResult result;
        result.completed = true;

        const int resultCount = lua_gettop(thread);
        result.returnValues.reserve(static_cast<std::size_t>(resultCount));
        for (int index = 1; index <= resultCount; ++index)
        {
            result.returnValues.push_back(ReadCallbackValue(thread, index));
        }

        lua_settop(thread, 0);
        return result;
    }

    LuaCoroutineResult result = ReadCoroutineYield(thread, status);
    lua_settop(thread, 0);
    return result;
}

} // namespace

[[nodiscard]] bool InstallBitLibrary(sol::state& state)
{
    lua_State* luaState = state.lua_state();

    lua_getglobal(luaState, LUA_BITLIBNAME);
    if (lua_istable(luaState, -1) == 0)
    {
        lua_pop(luaState, 1);
        luaopen_bit(luaState);
        if (lua_istable(luaState, -1) == 0)
        {
            lua_pop(luaState, 1);
            return false;
        }

        lua_pushvalue(luaState, -1);
        lua_setglobal(luaState, LUA_BITLIBNAME);
    }

    lua_pop(luaState, 1);
    return true;
}

struct LuaHost::Impl
{
    struct RetainedCoroutine
    {
        int                                    threadRef        = LUA_NOREF;
        int                                    argumentTableRef = LUA_NOREF;
        std::vector<std::string>               numberFieldNames;
        std::shared_ptr<LuaHandleResolverSlot> resolverSlot;
        LuaCoroutineOwnership                  ownership;
    };

    explicit Impl(std::filesystem::path scriptsRoot)
    : resolver(std::move(scriptsRoot))
    , random(ProductionRandomSeed())
    {
        state.open_libraries(
            sol::lib::base,
            sol::lib::package,
            sol::lib::coroutine,
            sol::lib::table,
            sol::lib::string,
            sol::lib::math);
        SetPackagePath(state, resolver.ScriptsRoot());
        static_cast<void>(InstallBitLibrary(state));
        handles.Install(state.lua_state());
        InstallLuaMathRandom(state, random);
        lua_State* luaState = state.lua_state();
        lua_getglobal(luaState, "bahamut");
        if (lua_istable(luaState, -1) == 0)
        {
            lua_pop(luaState, 1);
            lua_newtable(luaState);
            lua_pushvalue(luaState, -1);
            lua_setglobal(luaState, "bahamut");
        }
        // Startup scripts may log at load time.
        InstallScriptLog(luaState);
        lua_pop(luaState, 1);
        LoadStartupScripts(state, resolver.ScriptsRoot(), startupLoadFailures);
        lua_getglobal(luaState, "bahamut");
        if (lua_istable(luaState, -1) == 0)
        {
            lua_pop(luaState, 1);
            lua_newtable(luaState);
            lua_pushvalue(luaState, -1);
            lua_setglobal(luaState, "bahamut");
        }
        lua_pushcclosure(luaState, ReturnNormalizedScriptPath, 0);
        lua_setfield(luaState, -2, "normalizeScriptPath");
        lua_pushcclosure(luaState, ReturnNameLookupKey, 0);
        lua_setfield(luaState, -2, "nameKey");
        lua_pop(luaState, 1);
    }

    LuaScriptResolver                                     resolver;
    LuaRandomStream                                       random;
    sol::state                                            state;
    std::unordered_map<std::string, ItemLookupCatalogPtr> itemLookupCatalogs;
    LuaHandleRuntime                                      handles;
    // Any recorded startup failure makes the host unavailable to services.
    std::vector<std::string>                             startupLoadFailures;
    std::uint64_t                                        nextCoroutineId  = 1;
    std::uint64_t                                        scriptGeneration = 1;
    std::unordered_map<std::uint64_t, RetainedCoroutine> coroutineRefs;
    // Keeps lazy zone loading idempotent.
    std::unordered_set<std::string> loadedZones;
    // Watcher callbacks enqueue work that Tick dispatches on the main thread.
    std::unique_ptr<LuaFilewatcher> filewatcher;
    std::unique_ptr<LuaReloader>    reloader;
    // Supplied to the reloader when hot reload is enabled.
    LuaCache*             externalCache = nullptr;
    std::function<void()> onSettingsReloaded;

    void ReleaseCoroutineRefs(const RetainedCoroutine& coroutine)
    {
        lua_State* luaState = state.lua_state();
        if (coroutine.argumentTableRef != LUA_NOREF)
        {
            luaL_unref(luaState, LUA_REGISTRYINDEX, coroutine.argumentTableRef);
        }

        if (coroutine.threadRef != LUA_NOREF)
        {
            luaL_unref(luaState, LUA_REGISTRYINDEX, coroutine.threadRef);
        }
    }

    void AppendCoroutineRecordedState(
        LuaCoroutineResult&      result,
        const RetainedCoroutine& coroutine)
    {
        lua_State* luaState = state.lua_state();
        if (coroutine.argumentTableRef != LUA_NOREF)
        {
            lua_rawgeti(luaState, LUA_REGISTRYINDEX, coroutine.argumentTableRef);
            for (const std::string& fieldName : coroutine.numberFieldNames)
            {
                LuaCallbackTableNumberField field;
                field.name = fieldName;
                lua_getfield(luaState, -1, field.name.c_str());
                if (lua_isnumber(luaState, -1) != 0)
                {
                    field.value = lua_tonumber(luaState, -1);
                }
                lua_pop(luaState, 1);
                result.numberFields.push_back(std::move(field));
            }

            std::vector<LuaCallbackTableRecordedCall> calls =
                ReadAndClearRecordedCalls(luaState, -1);
            result.recordedCalls.insert(
                result.recordedCalls.end(),
                std::make_move_iterator(calls.begin()),
                std::make_move_iterator(calls.end()));
            lua_pop(luaState, 1);
        }

        std::vector<LuaCallbackTableRecordedCall> globalRecordedCalls =
            ReadAndClearGlobalRecordedCalls(luaState);
        result.recordedCalls.insert(
            result.recordedCalls.end(),
            std::make_move_iterator(globalRecordedCalls.begin()),
            std::make_move_iterator(globalRecordedCalls.end()));
    }
};

LuaCallbackArgument LuaCallbackArgument::Nil()
{
    return {};
}

LuaCallbackTableField LuaCallbackTableField::Nil(std::string name)
{
    LuaCallbackTableField field;
    field.name = std::move(name);
    return field;
}

LuaCallbackTableField LuaCallbackTableField::Boolean(std::string name, bool value)
{
    LuaCallbackTableField field;
    field.name      = std::move(name);
    field.type      = LuaCallbackArgumentType::Boolean;
    field.boolValue = value;
    return field;
}

LuaCallbackTableField LuaCallbackTableField::Number(std::string name, double value)
{
    LuaCallbackTableField field;
    field.name        = std::move(name);
    field.type        = LuaCallbackArgumentType::Number;
    field.numberValue = value;
    return field;
}

LuaCallbackTableField LuaCallbackTableField::NumberIndex(std::int32_t key, double value)
{
    LuaCallbackTableField field;
    field.key         = LuaCallbackTableFieldKey::Integer;
    field.integerKey  = key;
    field.type        = LuaCallbackArgumentType::Number;
    field.numberValue = value;
    return field;
}

LuaCallbackTableField LuaCallbackTableField::String(std::string name, std::string value)
{
    LuaCallbackTableField field;
    field.name        = std::move(name);
    field.type        = LuaCallbackArgumentType::String;
    field.stringValue = std::move(value);
    return field;
}

LuaCallbackTableField LuaCallbackTableField::Table(
    std::string                        name,
    std::vector<LuaCallbackTableField> fields)
{
    LuaCallbackTableField field;
    field.name        = std::move(name);
    field.type        = LuaCallbackArgumentType::Table;
    field.tableFields = std::move(fields);
    return field;
}

LuaCallbackTableField LuaCallbackTableField::Table(
    std::string                           name,
    std::vector<LuaCallbackTableFunction> functions)
{
    LuaCallbackTableField field;
    field.name           = std::move(name);
    field.type           = LuaCallbackArgumentType::Table;
    field.tableFunctions = std::move(functions);
    return field;
}

LuaCallbackTableField LuaCallbackTableField::Table(
    std::string                           name,
    std::vector<LuaCallbackTableField>    fields,
    std::vector<LuaCallbackTableFunction> functions)
{
    LuaCallbackTableField field;
    field.name           = std::move(name);
    field.type           = LuaCallbackArgumentType::Table;
    field.tableFields    = std::move(fields);
    field.tableFunctions = std::move(functions);
    return field;
}

LuaCallbackTableFunction LuaCallbackTableFunction::Nil(std::string name)
{
    LuaCallbackTableFunction function;
    function.name = std::move(name);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::Boolean(std::string name, bool value)
{
    LuaCallbackTableFunction function;
    function.name       = std::move(name);
    function.returnType = LuaCallbackArgumentType::Boolean;
    function.boolValue  = value;
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::Number(std::string name, double value)
{
    LuaCallbackTableFunction function;
    function.name        = std::move(name);
    function.returnType  = LuaCallbackArgumentType::Number;
    function.numberValue = value;
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::String(std::string name, std::string value)
{
    LuaCallbackTableFunction function;
    function.name        = std::move(name);
    function.returnType  = LuaCallbackArgumentType::String;
    function.stringValue = std::move(value);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::BooleanForNumberArgumentSet(
    std::string               name,
    std::vector<std::int32_t> values)
{
    LuaCallbackTableFunction function;
    function.name              = std::move(name);
    function.mode              = LuaCallbackTableFunctionMode::BooleanForNumberArgumentSet;
    function.returnType        = LuaCallbackArgumentType::Boolean;
    function.numberArgumentSet = std::move(values);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::NumberForNumberArgumentMap(
    std::string               name,
    std::vector<std::int32_t> values)
{
    LuaCallbackTableFunction function;
    function.name              = std::move(name);
    function.mode              = LuaCallbackTableFunctionMode::NumberForNumberArgumentMap;
    function.returnType        = LuaCallbackArgumentType::Number;
    function.numberArgumentSet = std::move(values);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::NumberForStringArgumentMap(
    std::string                                 name,
    std::vector<std::pair<std::string, double>> values)
{
    LuaCallbackTableFunction function;
    function.name                    = std::move(name);
    function.mode                    = LuaCallbackTableFunctionMode::NumberForStringArgumentMap;
    function.returnType              = LuaCallbackArgumentType::Number;
    function.stringNumberArgumentMap = std::move(values);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecordCall(std::string name)
{
    LuaCallbackTableFunction function;
    function.name = std::move(name);
    function.mode = LuaCallbackTableFunctionMode::RecordCall;
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecordCallAndAddQuestLookup(
    std::string                              name,
    std::vector<LuaCallbackQuestLookupEntry> entries)
{
    LuaCallbackTableFunction function;
    function.name               = std::move(name);
    function.mode               = LuaCallbackTableFunctionMode::RecordCallAndAddQuestLookup;
    function.questLookupEntries = std::move(entries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecordCallWithLeadingNumber(
    std::string name,
    double      value)
{
    LuaCallbackTableFunction function;
    function.name          = std::move(name);
    function.mode          = LuaCallbackTableFunctionMode::RecordCallWithLeadingNumber;
    function.leadingNumber = value;
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecordCallWithOwnerActorId(
    std::string name,
    double      actorId)
{
    LuaCallbackTableFunction function;
    function.name          = std::move(name);
    function.mode          = LuaCallbackTableFunctionMode::RecordCallWithOwnerActorId;
    function.leadingNumber = actorId;
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecordCallWithLeadingNumberReturnGeneratedActor(
    std::string              name,
    double                   leadingNumber,
    double                   actorIdBase,
    std::vector<std::string> actorFunctionNames)
{
    LuaCallbackTableFunction function;
    function.name = std::move(name);
    function.mode =
        LuaCallbackTableFunctionMode::RecordCallWithLeadingNumberReturnGeneratedActor;
    function.returnType                   = LuaCallbackArgumentType::Table;
    function.leadingNumber                = leadingNumber;
    function.numberValue                  = actorIdBase;
    function.recordCallTableFunctionNames = std::move(actorFunctionNames);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecordGlobalCallReturnActorLookupByNumberArgument(
    std::string                              name,
    std::vector<LuaCallbackActorLookupEntry> entries)
{
    LuaCallbackTableFunction function;
    function.name = std::move(name);
    function.mode =
        LuaCallbackTableFunctionMode::RecordGlobalCallReturnActorLookupByNumberArgument;
    function.returnType         = LuaCallbackArgumentType::Table;
    function.actorLookupEntries = std::move(entries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecordCallReturnTable(
    std::string                           name,
    std::vector<LuaCallbackTableField>    fields,
    std::vector<LuaCallbackTableFunction> functions,
    bool                                  recordReturnedActorId)
{
    LuaCallbackTableFunction function;
    function.name                  = std::move(name);
    function.mode                  = LuaCallbackTableFunctionMode::RecordCallReturnTable;
    function.returnType            = LuaCallbackArgumentType::Table;
    function.tableFields           = std::move(fields);
    function.tableFunctions        = std::move(functions);
    function.recordReturnedActorId = recordReturnedActorId;
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecordGlobalCall(std::string name)
{
    LuaCallbackTableFunction function;
    function.name = std::move(name);
    function.mode = LuaCallbackTableFunctionMode::RecordGlobalCall;
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecordGlobalCallWithLeadingNumber(
    std::string name,
    double      value)
{
    LuaCallbackTableFunction function;
    function.name          = std::move(name);
    function.mode          = LuaCallbackTableFunctionMode::RecordGlobalCallWithLeadingNumber;
    function.leadingNumber = value;
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::ActorLookupByName(
    std::string                              name,
    std::vector<LuaCallbackActorLookupEntry> entries)
{
    LuaCallbackTableFunction function;
    function.name               = std::move(name);
    function.mode               = LuaCallbackTableFunctionMode::ActorLookupByName;
    function.returnType         = LuaCallbackArgumentType::Table;
    function.actorLookupEntries = std::move(entries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::ActorLookupById(
    std::string                              name,
    std::vector<LuaCallbackActorLookupEntry> entries)
{
    LuaCallbackTableFunction function;
    function.name               = std::move(name);
    function.mode               = LuaCallbackTableFunctionMode::ActorLookupById;
    function.returnType         = LuaCallbackArgumentType::Table;
    function.actorLookupEntries = std::move(entries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::ActorLookupByLookupKey(
    std::string                              name,
    std::vector<LuaCallbackActorLookupEntry> entries)
{
    LuaCallbackTableFunction function;
    function.name               = std::move(name);
    function.mode               = LuaCallbackTableFunctionMode::ActorLookupByLookupKey;
    function.actorLookupEntries = std::move(entries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::BooleanForQuestLookupByNameOrId(
    std::string                              name,
    std::vector<LuaCallbackQuestLookupEntry> entries)
{
    LuaCallbackTableFunction function;
    function.name               = std::move(name);
    function.mode               = LuaCallbackTableFunctionMode::BooleanForQuestLookupByNameOrId;
    function.questLookupEntries = std::move(entries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::QuestLookupByNameOrId(
    std::string                              name,
    std::vector<LuaCallbackQuestLookupEntry> entries)
{
    LuaCallbackTableFunction function;
    function.name               = std::move(name);
    function.mode               = LuaCallbackTableFunctionMode::QuestLookupByNameOrId;
    function.questLookupEntries = std::move(entries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::ItemPackageLookupById(
    std::string                                    name,
    std::vector<LuaCallbackItemPackageLookupEntry> entries,
    std::vector<std::string>                       functionNames,
    std::vector<LuaCallbackItemEntry>              itemEntries)
{
    LuaCallbackTableFunction function;
    function.name                         = std::move(name);
    function.mode                         = LuaCallbackTableFunctionMode::ItemPackageLookupById;
    function.returnType                   = LuaCallbackArgumentType::Table;
    function.itemPackageLookupEntries     = std::move(entries);
    function.recordCallTableFunctionNames = std::move(functionNames);
    function.itemEntries                  = std::move(itemEntries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::ItemLookupById(
    std::string                       name,
    std::vector<LuaCallbackItemEntry> entries)
{
    LuaCallbackTableFunction function;
    function.name        = std::move(name);
    function.mode        = LuaCallbackTableFunctionMode::ItemLookupById;
    function.returnType  = LuaCallbackArgumentType::Table;
    function.itemEntries = std::move(entries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::GuildleveLookupById(
    std::string                            name,
    std::vector<LuaCallbackGuildleveEntry> entries)
{
    LuaCallbackTableFunction function;
    function.name             = std::move(name);
    function.mode             = LuaCallbackTableFunctionMode::GuildleveLookupById;
    function.returnType       = LuaCallbackArgumentType::Table;
    function.guildleveEntries = std::move(entries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::StatusEffectLookupById(
    std::string                                     name,
    std::vector<LuaCallbackStatusEffectLookupEntry> entries)
{
    LuaCallbackTableFunction function;
    function.name                      = std::move(name);
    function.mode                      = LuaCallbackTableFunctionMode::StatusEffectLookupById;
    function.returnType                = LuaCallbackArgumentType::Table;
    function.statusEffectLookupEntries = std::move(entries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecipeLookupById(
    std::string                         name,
    std::vector<LuaCallbackRecipeEntry> entries)
{
    LuaCallbackTableFunction function;
    function.name          = std::move(name);
    function.mode          = LuaCallbackTableFunctionMode::RecipeLookupById;
    function.returnType    = LuaCallbackArgumentType::Table;
    function.recipeEntries = std::move(entries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecipeLookupByMats(
    std::string                         name,
    std::vector<LuaCallbackRecipeEntry> entries)
{
    LuaCallbackTableFunction function;
    function.name          = std::move(name);
    function.mode          = LuaCallbackTableFunctionMode::RecipeLookupByMats;
    function.returnType    = LuaCallbackArgumentType::Table;
    function.recipeEntries = std::move(entries);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecipeToMatIdTable(std::string name)
{
    LuaCallbackTableFunction function;
    function.name       = std::move(name);
    function.mode       = LuaCallbackTableFunctionMode::RecipeToMatIdTable;
    function.returnType = LuaCallbackArgumentType::Table;
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::RecipesToItemIdTable(std::string name)
{
    LuaCallbackTableFunction function;
    function.name       = std::move(name);
    function.mode       = LuaCallbackTableFunctionMode::RecipesToItemIdTable;
    function.returnType = LuaCallbackArgumentType::Table;
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::HandleResolverCall(std::string name)
{
    LuaCallbackTableFunction function;
    function.name = std::move(name);
    function.mode = LuaCallbackTableFunctionMode::HandleResolverCall;
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::Table(
    std::string                           name,
    std::vector<LuaCallbackTableFunction> functions)
{
    LuaCallbackTableFunction function;
    function.name           = std::move(name);
    function.returnType     = LuaCallbackArgumentType::Table;
    function.tableFunctions = std::move(functions);
    return function;
}

LuaCallbackTableFunction LuaCallbackTableFunction::Table(
    std::string                           name,
    std::vector<LuaCallbackTableField>    fields,
    std::vector<LuaCallbackTableFunction> functions)
{
    LuaCallbackTableFunction function;
    function.name           = std::move(name);
    function.returnType     = LuaCallbackArgumentType::Table;
    function.tableFields    = std::move(fields);
    function.tableFunctions = std::move(functions);
    return function;
}

LuaCallbackArgument LuaCallbackArgument::Boolean(bool value)
{
    LuaCallbackArgument argument;
    argument.type      = LuaCallbackArgumentType::Boolean;
    argument.boolValue = value;
    return argument;
}

LuaCallbackArgument LuaCallbackArgument::Number(double value)
{
    LuaCallbackArgument argument;
    argument.type        = LuaCallbackArgumentType::Number;
    argument.numberValue = value;
    return argument;
}

LuaCallbackArgument LuaCallbackArgument::String(std::string value)
{
    LuaCallbackArgument argument;
    argument.type        = LuaCallbackArgumentType::String;
    argument.stringValue = std::move(value);
    return argument;
}

LuaCallbackArgument LuaCallbackArgument::ActorId(std::uint32_t value)
{
    LuaCallbackArgument argument;
    argument.type    = LuaCallbackArgumentType::ActorId;
    argument.actorId = value;
    return argument;
}

LuaCallbackArgument LuaCallbackArgument::ItemRef(
    std::uint32_t actorId,
    std::uint8_t  unknown,
    std::uint8_t  slot,
    std::uint8_t  packageId)
{
    LuaCallbackArgument argument;
    argument.type             = LuaCallbackArgumentType::ItemRef;
    argument.actorId          = actorId;
    argument.itemRefUnknown   = unknown;
    argument.itemRefSlot      = slot;
    argument.itemRefPackageId = packageId;
    return argument;
}

LuaCallbackArgument LuaCallbackArgument::Handle(
    LuaHandleKey                           key,
    std::shared_ptr<LuaHandleResolverSlot> resolverSlot)
{
    LuaCallbackArgument argument;
    argument.type               = LuaCallbackArgumentType::Handle;
    argument.handleKey          = key;
    argument.handleResolverSlot = std::move(resolverSlot);
    return argument;
}

LuaCallbackArgument LuaCallbackArgument::Table(std::vector<LuaCallbackTableFunction> functions)
{
    LuaCallbackArgument argument;
    argument.type           = LuaCallbackArgumentType::Table;
    argument.tableFunctions = std::move(functions);
    return argument;
}

LuaCallbackArgument LuaCallbackArgument::Table(
    std::vector<LuaCallbackTableField>    fields,
    std::vector<LuaCallbackTableFunction> functions)
{
    LuaCallbackArgument argument;
    argument.type           = LuaCallbackArgumentType::Table;
    argument.tableFields    = std::move(fields);
    argument.tableFunctions = std::move(functions);
    return argument;
}

bool LuaHostStatus::Succeeded() const
{
    return error == LuaHostError::None;
}

bool LuaCallbackResult::Succeeded() const
{
    return error == LuaHostError::None;
}

bool LuaCallbackTableReadResult::Succeeded() const
{
    return error == LuaHostError::None;
}

bool LuaCoroutineResult::Succeeded() const
{
    return error == LuaHostError::None;
}

LuaHost::LuaHost(std::filesystem::path scriptsRoot)
: impl_(std::make_unique<Impl>(std::move(scriptsRoot)))
{
}

LuaHost::~LuaHost()
{
    for (const auto& [id, coroutine] : impl_->coroutineRefs)
    {
        impl_->ReleaseCoroutineRefs(coroutine);
        impl_->handles.UnregisterCoroutine(id);
    }
    impl_->coroutineRefs.clear();
}

const LuaScriptResolver& LuaHost::Resolver() const
{
    return impl_->resolver;
}

void LuaHost::ReseedRandomForTesting(std::uint64_t seed)
{
    impl_->random.Reseed(seed);
}

void LuaHost::SetHandleResolver(std::shared_ptr<const LuaHandleResolver> resolver)
{
    impl_->handles.SetResolver(std::move(resolver));
}

LuaHandleRuntime& LuaHost::Handles()
{
    return impl_->handles;
}

const LuaHandleRuntime& LuaHost::Handles() const
{
    return impl_->handles;
}

std::span<const std::string> LuaHost::StartupLoadFailures() const
{
    return impl_->startupLoadFailures;
}

bool LuaHost::StartupSucceeded() const
{
    return impl_->startupLoadFailures.empty();
}

LuaHostStatus LuaHost::RequireModule(std::string_view moduleName)
{
    LuaScriptResolveResult resolved = impl_->resolver.ResolveModule(moduleName);
    if (!resolved.Succeeded())
    {
        return { LuaHostError::ScriptResolveFailed, resolved.error, {} };
    }

    sol::protected_function        require       = impl_->state["require"];
    sol::protected_function_result requireResult = require(std::string(moduleName));
    if (!requireResult.valid())
    {
        sol::error error = requireResult;
        return { LuaHostError::ScriptLoadFailed, LuaScriptResolveError::None, error.what() };
    }

    return {};
}

LuaHostStatus LuaHost::PreloadGlobalScript()
{
    // A root global.lua remains supported after startup directory loading.
    LuaScriptResolveResult resolved = impl_->resolver.ResolveScript("global");
    if (!resolved.Succeeded() && resolved.error == LuaScriptResolveError::NotFound)
    {
        return {};
    }
    return RequireModule("global");
}

LuaHostStatus LuaHost::EnsureZoneLoaded(std::string_view zoneName)
{
    if (zoneName.empty())
    {
        return {};
    }
    std::string key(zoneName);
    auto [it, inserted] = impl_->loadedZones.insert(std::move(key));
    if (!inserted)
    {
        return {};
    }
    LoadZoneScripts(impl_->state, impl_->resolver.ScriptsRoot(), zoneName);
    return {};
}

LuaHostStatus LuaHost::ExecuteScriptFile(const std::filesystem::path& path)
{
    std::error_code errorCode;
    if (!std::filesystem::is_regular_file(path, errorCode))
    {
        return {
            LuaHostError::ScriptResolveFailed,
            LuaScriptResolveError::NotFound,
            "script file not found"
        };
    }
    sol::protected_function_result result = SafeScriptFileWithSource(
        impl_->state, path, ScriptRoots(impl_->resolver.ScriptsRoot()));
    if (!result.valid())
    {
        ClearFailedQuestRegistrations(
            impl_->state,
            path,
            impl_->resolver.ScriptsRoot());
        sol::error error = result;
        return {
            LuaHostError::ScriptLoadFailed,
            LuaScriptResolveError::None,
            error.what()
        };
    }
    return {};
}

namespace
{

// Missing helper tables or functions are a non-error during reload.
[[nodiscard]] LuaHostStatus CallBahamutMemberStringFunction(
    sol::state&      state,
    const char*      tableField,
    const char*      functionField,
    std::string_view argument)
{
    lua_State* L   = state.lua_state();
    const int  top = lua_gettop(L);
    lua_getglobal(L, "bahamut");
    if (!lua_istable(L, -1))
    {
        lua_settop(L, top);
        return {};
    }
    lua_getfield(L, -1, tableField);
    if (!lua_istable(L, -1))
    {
        lua_settop(L, top);
        return {};
    }
    lua_getfield(L, -1, functionField);
    if (!lua_isfunction(L, -1))
    {
        lua_settop(L, top);
        return {};
    }
    lua_pushlstring(L, argument.data(), argument.size());
    const int callError = lua_pcall(L, 1, 0, 0);
    if (callError != 0)
    {
        std::string message =
            lua_isstring(L, -1) != 0
                ? std::string(lua_tostring(L, -1))
                : std::string("lua call failed");
        lua_settop(L, top);
        return { LuaHostError::ScriptCallFailed, LuaScriptResolveError::None, message };
    }
    lua_settop(L, top);
    return {};
}

} // namespace

LuaHostStatus LuaHost::ClearNpcZoneEntries(std::string_view zoneName)
{
    return CallBahamutMemberStringFunction(
        impl_->state, "npc", "clearZoneEntries", zoneName);
}

LuaHostStatus LuaHost::ClearNpcEntriesFromSource(std::string_view sourcePath)
{
    return CallBahamutMemberStringFunction(
        impl_->state, "npc", "clearFromSource", sourcePath);
}

LuaHostStatus LuaHost::ClearQuestEntriesFromSource(std::string_view sourcePath)
{
    for (const char* registryName : { "questDispatch", "quest", "director", "guildleve" })
    {
        LuaHostStatus status = CallBahamutMemberStringFunction(
            impl_->state, registryName, "clearFromSource", sourcePath);
        if (!status.Succeeded())
        {
            return status;
        }
    }
    return {};
}

LuaHostStatus LuaHost::BeginModuleReload(std::string_view moduleName)
{
    return CallBahamutMemberStringFunction(
        impl_->state, "module", "_beginReload", moduleName);
}

LuaHostStatus LuaHost::CommitModuleReload(std::string_view moduleName)
{
    return CallBahamutMemberStringFunction(
        impl_->state, "module", "_commitReload", moduleName);
}

LuaHostStatus LuaHost::AbortModuleReload(std::string_view moduleName)
{
    return CallBahamutMemberStringFunction(
        impl_->state, "module", "_abortReload", moduleName);
}

void LuaHost::EnableHotReload(bool enabled)
{
    if (enabled)
    {
        if (impl_->filewatcher != nullptr)
        {
            return;
        }
        impl_->filewatcher = std::make_unique<LuaFilewatcher>(
            std::vector<WatchRoot>{
                WatchRoot{ impl_->resolver.ScriptsRoot(), false },
                // Include module manifests and data changes.
                WatchRoot{ impl_->resolver.ScriptsRoot().parent_path() / "modules", true },
                // Settings changes reload only Lua files.
                WatchRoot{ impl_->resolver.ScriptsRoot().parent_path() / "settings", false } });
        impl_->reloader = std::make_unique<LuaReloader>(
            *this, impl_->resolver.ScriptsRoot(), impl_->externalCache, impl_->onSettingsReloaded);
        // Seed mtimes before reporting changes.
        impl_->filewatcher->PollOnce();
        (void)impl_->filewatcher->DrainEvents();
        impl_->filewatcher->Start();
        return;
    }

    if (impl_->filewatcher == nullptr)
    {
        return;
    }
    impl_->filewatcher->Stop();
    impl_->filewatcher.reset();
    impl_->reloader.reset();
}

bool LuaHost::IsHotReloadEnabled() const
{
    return impl_->filewatcher != nullptr;
}

LuaHostStatus LuaHost::ReloadScriptFile(std::string_view scriptPath)
{
    // globals stays one level deep; the content roots hold nested folders.
    struct ReloadRoot
    {
        std::string_view name;
        bool             nested;
    };

    static constexpr std::array<ReloadRoot, 4> kReloadRoots{ {
        { "globals", false },
        { "quests", true },
        { "instances", true },
        { "directors", true },
    } };
    constexpr std::string_view                 kReloadRootsMessage =
        "explicit reload is limited to Lua files in scripts/globals, "
        "scripts/quests, scripts/instances and scripts/directors";

    const std::filesystem::path        relative(scriptPath);
    std::vector<std::filesystem::path> parts(relative.begin(), relative.end());
    const ReloadRoot*                  root = nullptr;
    if (!parts.empty())
    {
        for (const ReloadRoot& candidate : kReloadRoots)
        {
            // Compared as text so a case variant is refused on any filesystem.
            if (parts.front().generic_string() == candidate.name)
            {
                root = &candidate;
            }
        }
    }
    bool shapeOk = root != nullptr && !relative.is_absolute() && relative.extension() == ".lua" &&
                   parts.size() >= 2 && (root->nested || parts.size() == 2);
    for (std::size_t index = 1; shapeOk && index < parts.size(); ++index)
    {
        shapeOk = !parts[index].empty() && !parts[index].has_root_path() &&
                  parts[index] != std::filesystem::path(".") &&
                  parts[index] != std::filesystem::path("..");
    }
    if (!shapeOk)
    {
        return { LuaHostError::ScriptResolveFailed, LuaScriptResolveError::UnsafePath, std::string(kReloadRootsMessage) };
    }

    std::error_code             errorCode;
    const std::filesystem::path scriptsRoot = std::filesystem::canonical(
        impl_->resolver.ScriptsRoot(), errorCode);
    if (errorCode)
    {
        return {
            LuaHostError::ScriptResolveFailed,
            LuaScriptResolveError::UnsafePath,
            "explicit reload could not resolve the scripts root"
        };
    }

    const std::filesystem::path rootDir = std::filesystem::weakly_canonical(
        scriptsRoot / root->name, errorCode);
    if (errorCode || rootDir.parent_path() != scriptsRoot ||
        rootDir.filename() != std::filesystem::path(root->name))
    {
        return {
            LuaHostError::ScriptResolveFailed,
            LuaScriptResolveError::UnsafePath,
            "explicit reload could not resolve " + std::string(root->name) + " safely"
        };
    }

    // No component below the root may be a link, so the canonical path below
    // cannot leave the root through one.
    std::filesystem::path walked = rootDir;
    for (std::size_t index = 1; index < parts.size(); ++index)
    {
        walked /= parts[index];
        const std::filesystem::file_status walkedStatus =
            std::filesystem::symlink_status(walked, errorCode);
        if (walkedStatus.type() == std::filesystem::file_type::not_found)
        {
            return { LuaHostError::ScriptResolveFailed, LuaScriptResolveError::NotFound, "explicit reload file not found" };
        }
        if (errorCode || std::filesystem::is_symlink(walkedStatus) ||
            (index + 1 < parts.size()
                 ? !std::filesystem::is_directory(walkedStatus)
                 : !std::filesystem::is_regular_file(walkedStatus)))
        {
            return {
                LuaHostError::ScriptResolveFailed,
                LuaScriptResolveError::UnsafePath,
                "explicit reload path escapes scripts/" + std::string(root->name)
            };
        }
    }

    const std::filesystem::path path  = std::filesystem::weakly_canonical(walked, errorCode);
    const std::filesystem::path below = path.lexically_relative(rootDir);
    if (errorCode || below.empty() || *below.begin() == std::filesystem::path(".."))
    {
        return {
            LuaHostError::ScriptResolveFailed,
            LuaScriptResolveError::UnsafePath,
            "explicit reload path escapes scripts/" + std::string(root->name)
        };
    }

    LuaReloader fallback(
        *this,
        impl_->resolver.ScriptsRoot(),
        impl_->externalCache,
        impl_->onSettingsReloaded);
    LuaReloader&    reloader = impl_->reloader != nullptr ? *impl_->reloader : fallback;
    LuaReloadResult result   = reloader.ReloadFile(
        FileChangeEvent{ path, FileChangeKind::Modified });
    if (result.action == LuaReloadAction::Reloaded)
    {
        return {};
    }

    return {
        LuaHostError::ScriptLoadFailed,
        LuaScriptResolveError::None,
        result.detail.empty() ? "script reload was skipped" : result.detail
    };
}

void LuaHost::SetLuaCache(LuaCache* cache)
{
    impl_->externalCache = cache;
}

void LuaHost::SetSettingsReloadedCallback(std::function<void()> callback)
{
    impl_->onSettingsReloaded = std::move(callback);
}

lua_State* LuaHost::RawState() const
{
    return impl_->state.lua_state();
}

std::size_t LuaHost::Tick()
{
    if (impl_->filewatcher == nullptr || impl_->reloader == nullptr)
    {
        return 0;
    }
    std::vector<FileChangeEvent> events = impl_->filewatcher->DrainEvents();
    for (const FileChangeEvent& event : events)
    {
        LuaReloadResult result = impl_->reloader->ReloadFile(event);
        if (result.action == LuaReloadAction::Reloaded)
        {
            std::fprintf(stderr, "lua: hot-reload: %s\n", result.sourcePath.c_str());
        }
        else if (result.action == LuaReloadAction::Cleared)
        {
            std::fprintf(stderr, "lua: hot-reload cleared: %s\n", result.sourcePath.c_str());
        }
        else if (result.action == LuaReloadAction::Failed)
        {
            std::fprintf(
                stderr,
                "lua: hot-reload failed for %s: %s\n",
                result.sourcePath.c_str(),
                result.detail.c_str());
        }
    }
    return events.size();
}

namespace
{

// Preload the owning zone before resolving zone or instance scripts.
[[nodiscard]] std::optional<std::string_view> ZoneFolderForScriptPath(std::string_view scriptPath)
{
    constexpr std::string_view kZonesPrefix     = "zones/";
    constexpr std::string_view kInstancesPrefix = "instances/";
    if (scriptPath.rfind(kZonesPrefix, 0) == 0)
    {
        std::string_view remainder = scriptPath.substr(kZonesPrefix.size());
        std::size_t      slash     = remainder.find('/');
        if (slash != std::string_view::npos && slash > 0)
        {
            return remainder.substr(0, slash);
        }
        return std::nullopt;
    }
    if (scriptPath.rfind(kInstancesPrefix, 0) == 0)
    {
        std::string_view remainder     = scriptPath.substr(kInstancesPrefix.size());
        std::size_t      categorySlash = remainder.find('/');
        if (categorySlash == std::string_view::npos || categorySlash == 0)
        {
            return std::nullopt;
        }
        std::string_view zonePart  = remainder.substr(categorySlash + 1);
        std::size_t      zoneSlash = zonePart.find('/');
        if (zoneSlash != std::string_view::npos && zoneSlash > 0)
        {
            return zonePart.substr(0, zoneSlash);
        }
        return std::nullopt;
    }
    return std::nullopt;
}

} // namespace

LuaHostStatus LuaHost::LoadScript(std::string_view scriptPath)
{
    // Load zone defaults and NPC entries before resolving a zone or instance script.
    if (const std::optional<std::string_view> zoneFolder = ZoneFolderForScriptPath(scriptPath))
    {
        static_cast<void>(EnsureZoneLoaded(*zoneFolder));
    }

    LuaScriptResolveResult resolved = impl_->resolver.ResolveScript(scriptPath);
    if (!resolved.Succeeded())
    {
        return { LuaHostError::ScriptResolveFailed, resolved.error, {} };
    }

    std::optional<std::string> source = ReadScriptSource(resolved.path);
    if (!source.has_value())
    {
        return {
            LuaHostError::ScriptLoadFailed,
            LuaScriptResolveError::None,
            "unable to read Lua script"
        };
    }

    sol::protected_function_result loadResult =
        impl_->state.safe_script(
            NormalizeLuaSource(std::move(*source)),
            sol::script_pass_on_error);
    if (!loadResult.valid())
    {
        sol::error error = loadResult;
        return { LuaHostError::ScriptLoadFailed, LuaScriptResolveError::None, error.what() };
    }

    return {};
}

LuaHostStatus LuaHost::SetGlobalCallbackFunction(
    const LuaCallbackTableFunction& function)
{
    if (function.name.empty())
    {
        return {
            LuaHostError::ScriptCallFailed,
            LuaScriptResolveError::None,
            "Lua global callback function name is empty"
        };
    }

    lua_State* state = impl_->state.lua_state();
    if (function.mode == LuaCallbackTableFunctionMode::ItemLookupById)
    {
        auto& catalog = impl_->itemLookupCatalogs[function.name];
        if (!catalog || !SameItemCatalog(*catalog, function.itemEntries))
        {
            catalog = std::make_shared<const ItemLookupCatalog>(function.itemEntries);
        }
        PushLazyItemLookupFunction(state, catalog);
    }
    else
    {
        impl_->itemLookupCatalogs.erase(function.name);
        PushCallbackTableFunction(state, function);
    }
    lua_setglobal(state, function.name.c_str());
    return {};
}

namespace
{

// Leaves the stack unchanged when the global function is missing.
bool PushGlobalCallable(lua_State* state, std::string_view functionName)
{
    lua_getglobal(state, std::string(functionName).c_str());
    if (lua_isfunction(state, -1) == 0)
    {
        lua_pop(state, 1);
        return false;
    }
    return true;
}

// Leaves the stack unchanged when the resolved function is invalid.
bool PushCallableFunction(lua_State* state, const sol::function& function)
{
    if (!function.valid())
    {
        return false;
    }
    sol::stack::push(state, function);
    return true;
}

} // namespace

LuaHostStatus LuaHost::CallGlobalFunction(std::string_view functionName)
{
    return CallGlobalFunction(functionName, std::span<const LuaCallbackArgument>());
}

LuaHostStatus LuaHost::ClearGlobal(std::string_view globalName)
{
    impl_->itemLookupCatalogs.erase(std::string(globalName));
    lua_State* state = impl_->state.lua_state();
    lua_pushnil(state);
    lua_setglobal(state, std::string(globalName).c_str());
    return {};
}

LuaHostStatus LuaHost::CallGlobalFunction(
    std::string_view                     functionName,
    std::span<const LuaCallbackArgument> arguments)
{
    if (arguments.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    {
        return {
            LuaHostError::ScriptCallFailed,
            LuaScriptResolveError::None,
            "Too many Lua callback arguments"
        };
    }

    lua_State* state = impl_->state.lua_state();
    if (!PushGlobalCallable(state, functionName))
    {
        return { LuaHostError::MissingGlobal, LuaScriptResolveError::None, {} };
    }

    for (const LuaCallbackArgument& argument : arguments)
    {
        PushCallbackArgument(state, argument);
    }

    const int status = lua_pcall(state, static_cast<int>(arguments.size()), 0, 0);
    if (status != LUA_OK)
    {
        std::string message = StackString(state, -1);
        lua_pop(state, 1);
        return { LuaHostError::ScriptCallFailed, LuaScriptResolveError::None, message };
    }

    return {};
}

LuaCallbackResult LuaHost::CallFunctionWithResult(
    const sol::function&                 function,
    std::span<const LuaCallbackArgument> arguments)
{
    if (arguments.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    {
        return {
            LuaHostError::ScriptCallFailed,
            LuaScriptResolveError::None,
            "Too many Lua callback arguments",
            {}
        };
    }

    lua_State* state       = impl_->state.lua_state();
    const int  originalTop = lua_gettop(state);
    if (!PushCallableFunction(state, function))
    {
        lua_settop(state, originalTop);
        return { LuaHostError::MissingGlobal, LuaScriptResolveError::None, "Lua hook function is missing", {} };
    }

    for (const LuaCallbackArgument& argument : arguments)
    {
        PushCallbackArgument(state, argument);
    }

    const int status = lua_pcall(state, static_cast<int>(arguments.size()), LUA_MULTRET, 0);
    if (status != LUA_OK)
    {
        std::string message = StackString(state, -1);
        lua_settop(state, originalTop);
        return { LuaHostError::ScriptCallFailed, LuaScriptResolveError::None, message, {} };
    }

    LuaCallbackResult result;
    const int         resultCount = lua_gettop(state) - originalTop;
    result.returnValues.reserve(static_cast<std::size_t>(resultCount));
    for (int index = originalTop + 1; index <= lua_gettop(state); ++index)
    {
        result.returnValues.push_back(ReadCallbackValue(state, index));
    }

    lua_settop(state, originalTop);
    return result;
}

LuaCallbackTableReadResult LuaHost::CallGlobalFunctionAndReadArgumentTable(
    std::string_view                     functionName,
    std::span<const LuaCallbackArgument> arguments,
    std::size_t                          argumentIndex,
    std::span<const std::string_view>    numberFieldNames)
{
    if (arguments.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    {
        return {
            LuaHostError::ScriptCallFailed,
            LuaScriptResolveError::None,
            "Too many Lua callback arguments",
            {}
        };
    }

    if (argumentIndex >= arguments.size())
    {
        return {
            LuaHostError::ScriptCallFailed,
            LuaScriptResolveError::None,
            "Lua callback table argument index is out of range",
            {}
        };
    }

    lua_State* state       = impl_->state.lua_state();
    const int  originalTop = lua_gettop(state);
    int        tableRef    = LUA_NOREF;
    ClearGlobalRecordedCalls(state);

    if (!PushGlobalCallable(state, functionName))
    {
        lua_settop(state, originalTop);
        return { LuaHostError::MissingGlobal, LuaScriptResolveError::None, {}, {} };
    }

    for (std::size_t index = 0; index < arguments.size(); ++index)
    {
        PushCallbackArgument(state, arguments[index]);
        if (index == argumentIndex && lua_istable(state, -1) != 0)
        {
            lua_pushvalue(state, -1);
            tableRef = luaL_ref(state, LUA_REGISTRYINDEX);
        }
    }

    const int status = lua_pcall(state, static_cast<int>(arguments.size()), 0, 0);
    if (status != LUA_OK)
    {
        std::string message = StackString(state, -1);
        if (tableRef != LUA_NOREF)
        {
            luaL_unref(state, LUA_REGISTRYINDEX, tableRef);
        }
        lua_settop(state, originalTop);
        return { LuaHostError::ScriptCallFailed, LuaScriptResolveError::None, message, {} };
    }

    LuaCallbackTableReadResult result;
    result.numberFields.reserve(numberFieldNames.size());
    if (tableRef != LUA_NOREF)
    {
        lua_rawgeti(state, LUA_REGISTRYINDEX, tableRef);
        for (std::string_view fieldName : numberFieldNames)
        {
            LuaCallbackTableNumberField field;
            field.name = std::string(fieldName);
            lua_getfield(state, -1, field.name.c_str());
            if (lua_isnumber(state, -1) != 0)
            {
                field.value = lua_tonumber(state, -1);
            }
            lua_pop(state, 1);
            result.numberFields.push_back(std::move(field));
        }
        result.recordedCalls = ReadRecordedCalls(state, -1);
        lua_pop(state, 1);
        luaL_unref(state, LUA_REGISTRYINDEX, tableRef);
    }

    std::vector<LuaCallbackTableRecordedCall> globalRecordedCalls =
        ReadGlobalRecordedCalls(state);
    result.recordedCalls.insert(
        result.recordedCalls.end(),
        std::make_move_iterator(globalRecordedCalls.begin()),
        std::make_move_iterator(globalRecordedCalls.end()));

    lua_settop(state, originalTop);
    return result;
}

namespace
{

// Pushes a cached entity table or leaves the stack empty.
bool PushCachedEntity(
    lua_State*       state,
    const char*      cacheNamespace,
    const char*      indexField,
    std::string_view entityKey)
{
    lua_getglobal(state, "bahamut");
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return false;
    }

    lua_getfield(state, -1, cacheNamespace);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 2);
        return false;
    }

    lua_getfield(state, -1, indexField);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 3);
        return false;
    }

    lua_pushlstring(state, entityKey.data(), entityKey.size());
    lua_gettable(state, -2);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 4);
        return false;
    }

    lua_replace(state, -4);
    lua_pop(state, 2);
    return true;
}

bool PushCachedEntityByNumber(
    lua_State*  state,
    const char* cacheNamespace,
    const char* indexField,
    lua_Integer entityKey)
{
    lua_getglobal(state, "bahamut");
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return false;
    }

    lua_getfield(state, -1, cacheNamespace);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 2);
        return false;
    }

    lua_getfield(state, -1, indexField);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 3);
        return false;
    }

    lua_pushinteger(state, entityKey);
    lua_gettable(state, -2);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 4);
        return false;
    }

    lua_replace(state, -4);
    lua_pop(state, 2);
    return true;
}

// Action leaves may omit their battle hook; the shared runner is the default.
// The per-type default scripts under the player folders are fallbacks that
// deliberately stay hookless.
const char* DefaultActionHookName(const std::string_view cacheKey)
{
    if (cacheKey.rfind("actions/mobskills/", 0) == 0)
    {
        return "onMobBattleCommand";
    }
    constexpr std::string_view kDefaultLeaf = "/default";
    if (cacheKey.size() >= kDefaultLeaf.size() &&
        cacheKey.compare(cacheKey.size() - kDefaultLeaf.size(), kDefaultLeaf.size(), kDefaultLeaf) == 0)
    {
        return nullptr;
    }
    for (const std::string_view folder : { "actions/abilities/", "actions/spells/", "actions/weaponskills/" })
    {
        if (cacheKey.rfind(folder, 0) == 0)
        {
            return "onBattleCommand";
        }
    }
    return nullptr;
}

// Installs the default hook on a freshly cached action leaf so module
// overrides and test wrappers see the same function the dispatcher calls.
void InstallDefaultActionHook(lua_State* state, const std::string_view cacheKey)
{
    const char* hookName = DefaultActionHookName(cacheKey);
    if (hookName == nullptr || !PushCachedEntity(state, "scriptCache", "_byScriptPath", cacheKey))
    {
        return;
    }

    lua_pushstring(state, hookName);
    lua_rawget(state, -2);
    const bool defined = lua_isnil(state, -1) == 0;
    lua_pop(state, 1);
    if (!defined &&
        luaL_loadstring(
            state,
            "local leaf = ... return function(source, target, command) "
            "return bahamut.actions.run(leaf, source, target, command) end") == LUA_OK)
    {
        lua_pushvalue(state, -2);
        if (lua_pcall(state, 1, 1, 0) == LUA_OK)
        {
            lua_pushstring(state, hookName);
            lua_insert(state, -2);
            lua_rawset(state, -3);
        }
        else
        {
            lua_pop(state, 1);
        }
    }
    else if (!defined)
    {
        lua_pop(state, 1);
    }
    lua_pop(state, 1);
}

// Missing cache namespaces, indexes, and keys are a non-error.
void ClearCachedEntity(
    lua_State*       state,
    const char*      cacheNamespace,
    const char*      indexField,
    std::string_view entityKey)
{
    lua_getglobal(state, "bahamut");
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        return;
    }

    lua_getfield(state, -1, cacheNamespace);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 2);
        return;
    }

    lua_getfield(state, -1, indexField);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 3);
        return;
    }

    lua_pushlstring(state, entityKey.data(), entityKey.size());
    lua_pushnil(state);
    lua_settable(state, -3);
    lua_pop(state, 3);
}

// Creates the cache index if needed and leaves it on the stack.
void PushOrCreateCachedEntityTable(
    lua_State*  state,
    const char* cacheNamespace,
    const char* indexField)
{
    lua_getglobal(state, "bahamut");
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setglobal(state, "bahamut");
    }

    lua_getfield(state, -1, cacheNamespace);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, -3, cacheNamespace);
    }

    lua_getfield(state, -1, indexField);
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, -3, indexField);
    }

    lua_replace(state, -3);
    lua_pop(state, 1);
}

} // namespace

bool LuaHost::HasCachedDirectorEntity(std::string_view classPath) const
{
    lua_State* state = impl_->state.lua_state();
    if (!PushCachedEntity(state, "director", "_byClassPath", classPath))
    {
        return false;
    }
    lua_pop(state, 1);
    return true;
}

bool LuaHost::HasCachedQuestById(std::uint32_t questId) const
{
    lua_State* state = impl_->state.lua_state();
    if (!PushCachedEntityByNumber(
            state, "quest", "_byQuestId", static_cast<lua_Integer>(questId)))
    {
        return false;
    }
    lua_pop(state, 1);
    return true;
}

sol::function LuaHost::ResolveFunctionFromQuestById(
    std::uint32_t    questId,
    std::string_view functionName)
{
    lua_State* state = impl_->state.lua_state();
    if (!PushCachedEntityByNumber(
            state, "quest", "_byQuestId", static_cast<lua_Integer>(questId)))
    {
        return sol::lua_nil;
    }

    lua_pushlstring(state, functionName.data(), functionName.size());
    lua_gettable(state, -2);
    if (lua_isfunction(state, -1) == 0)
    {
        lua_pop(state, 2);
        return sol::lua_nil;
    }

    sol::function resolved = sol::stack::get<sol::function>(state, -1);
    lua_pop(state, 2);
    return resolved;
}

sol::function LuaHost::ResolveFunctionFromDirectorEntity(
    std::string_view classPath,
    std::string_view functionName)
{
    lua_State* state = impl_->state.lua_state();
    if (!PushCachedEntity(state, "director", "_byClassPath", classPath))
    {
        return sol::lua_nil;
    }

    lua_pushlstring(state, functionName.data(), functionName.size());
    lua_gettable(state, -2);
    if (lua_isfunction(state, -1) == 0)
    {
        lua_pop(state, 2);
        return sol::lua_nil;
    }

    sol::function resolved = sol::stack::get<sol::function>(state, -1);
    lua_pop(state, 2);
    return resolved;
}

sol::function LuaHost::ResolveFunctionFromActorTemplate(
    std::string_view scriptPath,
    std::string_view functionName)
{
    lua_State* state = impl_->state.lua_state();
    if (!PushCachedEntity(state, "actorTemplate", "_byClassPath", scriptPath))
    {
        return sol::lua_nil;
    }

    lua_pushlstring(state, functionName.data(), functionName.size());
    lua_gettable(state, -2);
    if (lua_isfunction(state, -1) == 0)
    {
        lua_pop(state, 2);
        return sol::lua_nil;
    }

    sol::function resolved = sol::stack::get<sol::function>(state, -1);
    lua_pop(state, 2);
    return resolved;
}

sol::function LuaHost::ResolveFunctionFromScriptCache(
    std::string_view scriptPath,
    std::string_view functionName)
{
    const std::string cacheKey = NormalizeScriptPath(scriptPath).cacheKey;
    if (cacheKey.empty())
    {
        return sol::lua_nil;
    }

    lua_State* state = impl_->state.lua_state();
    if (!PushCachedEntity(state, "scriptCache", "_byScriptPath", cacheKey))
    {
        return sol::lua_nil;
    }

    // rawget prevents the environment fallback from claiming a global function.
    lua_pushlstring(state, functionName.data(), functionName.size());
    lua_rawget(state, -2);
    if (lua_isfunction(state, -1) == 0)
    {
        lua_pop(state, 2);
        return sol::lua_nil;
    }

    sol::function resolved = sol::stack::get<sol::function>(state, -1);
    lua_pop(state, 2);
    return resolved;
}

void LuaHost::ClearScriptCacheEntry(std::string_view scriptPath)
{
    const std::string cacheKey = NormalizeScriptPath(scriptPath).cacheKey;
    if (cacheKey.empty())
    {
        return;
    }
    ClearCachedEntity(impl_->state.lua_state(), "scriptCache", "_byScriptPath", cacheKey);

    LuaHostStatus hookStatus =
        CallBahamutMemberStringFunction(impl_->state, "module", "_onScriptCleared", cacheKey);
    if (!hookStatus.Succeeded())
    {
        std::fprintf(
            stderr,
            "lua: module override hook failed for %s: %s\n",
            cacheKey.c_str(),
            hookStatus.message.c_str());
    }
}

void LuaHost::ClearScriptCacheEntriesFromSource(std::string_view sourcePath)
{
    ClearScriptCacheEntry(sourcePath);
}

std::size_t LuaHost::DrainModuleDirtyTargets()
{
    sol::optional<sol::table> bahamutTable = impl_->state["bahamut"];
    if (!bahamutTable.has_value())
    {
        return 0;
    }
    sol::optional<sol::table> moduleTable = (*bahamutTable)["module"];
    if (!moduleTable.has_value())
    {
        return 0;
    }
    sol::optional<sol::protected_function> takeDirtyTargets =
        (*moduleTable)["_takeDirtyTargets"];
    if (!takeDirtyTargets.has_value())
    {
        return 0;
    }

    sol::protected_function_result result = (*takeDirtyTargets)();
    if (!result.valid())
    {
        sol::error error = result;
        std::fprintf(
            stderr,
            "lua: module dirty-target drain failed: %s\n",
            error.what());
        return 0;
    }
    if (result.get_type() != sol::type::table)
    {
        return 0;
    }

    sol::table  targets = result;
    std::size_t count   = 0;
    for (auto& entry : targets)
    {
        sol::object value = entry.second;
        if (!value.is<std::string>())
        {
            continue;
        }
        ClearScriptCacheEntry(value.as<std::string>());
        ++count;
    }
    return count;
}

std::vector<std::string> LuaHost::UnresolvedModuleOverrideTargets()
{
    std::vector<std::string> unresolved;

    sol::optional<sol::table> bahamutTable = impl_->state["bahamut"];
    if (!bahamutTable.has_value())
    {
        return unresolved;
    }
    sol::optional<sol::table> moduleTable = (*bahamutTable)["module"];
    if (!moduleTable.has_value())
    {
        return unresolved;
    }
    sol::optional<sol::protected_function> pendingOverrides =
        (*moduleTable)["_pendingOverrides"];
    if (!pendingOverrides.has_value())
    {
        return unresolved;
    }

    sol::protected_function_result result = (*pendingOverrides)();
    if (!result.valid())
    {
        sol::error error = result;
        std::fprintf(
            stderr,
            "lua: module pending-override query failed: %s\n",
            error.what());
        return unresolved;
    }
    if (result.get_type() != sol::type::table)
    {
        return unresolved;
    }

    sol::table entries = result;
    for (auto& row : entries)
    {
        sol::object entryObject = row.second;
        if (!entryObject.is<sol::table>())
        {
            continue;
        }
        sol::table                 entry      = entryObject.as<sol::table>();
        sol::optional<std::string> moduleName = entry["module"];
        sol::optional<std::string> path       = entry["path"];
        if (!moduleName.has_value() || !path.has_value())
        {
            continue;
        }

        LuaScriptResolveResult resolved = impl_->resolver.ResolveScript(*path);
        if (!resolved.Succeeded())
        {
            unresolved.push_back(*moduleName + ": " + *path);
        }
    }
    return unresolved;
}

LuaHostStatus LuaHost::LoadScriptCached(std::string_view scriptPath)
{
    const std::string cacheKey = NormalizeScriptPath(scriptPath).cacheKey;
    if (cacheKey.empty())
    {
        LuaScriptResolveResult resolved = impl_->resolver.ResolveScript(scriptPath);
        return { LuaHostError::ScriptResolveFailed, resolved.error, {} };
    }

    lua_State* state = impl_->state.lua_state();
    if (PushCachedEntity(state, "scriptCache", "_byScriptPath", cacheKey))
    {
        lua_pop(state, 1);
        return {};
    }

    // Load zone registrations before resolving a cached zone or instance script.
    if (const std::optional<std::string_view> zoneFolder = ZoneFolderForScriptPath(scriptPath))
    {
        static_cast<void>(EnsureZoneLoaded(*zoneFolder));
    }

    LuaScriptResolveResult resolved = impl_->resolver.ResolveScript(scriptPath);
    if (!resolved.Succeeded())
    {
        return { LuaHostError::ScriptResolveFailed, resolved.error, {} };
    }

    std::optional<std::string> source = ReadScriptSource(resolved.path);
    if (!source.has_value())
    {
        return {
            LuaHostError::ScriptLoadFailed,
            LuaScriptResolveError::None,
            "unable to read Lua script"
        };
    }

    sol::load_result loadResult = impl_->state.load(
        NormalizeLuaSource(std::move(*source)),
        resolved.path.string());
    if (!loadResult.valid())
    {
        sol::error error = loadResult;
        return { LuaHostError::ScriptLoadFailed, LuaScriptResolveError::None, error.what() };
    }

    // Each script environment falls back to _G without writing into it.
    sol::protected_function chunk = loadResult;
    sol::environment        env(impl_->state, sol::create, impl_->state.globals());
    sol::set_environment(env, chunk);

    // Cached NPC chunks share registration ownership with their zone preload.
    sol::table  bahamutTable                  = impl_->state["bahamut"];
    sol::object previousSource                = bahamutTable["_currentLoadingFile"];
    bahamutTable["_currentLoadingFile"]       = ComputeRepoRelativeSource(resolved.path, impl_->resolver.ScriptsRoot());
    sol::protected_function_result execResult = chunk();
    bahamutTable["_currentLoadingFile"]       = previousSource;
    if (!execResult.valid())
    {
        sol::error error = execResult;
        return { LuaHostError::ScriptLoadFailed, LuaScriptResolveError::None, error.what() };
    }

    // Cache a returned table, otherwise cache the script environment.
    // Inspect the raw return slot before any other stack traffic.
    std::optional<sol::table> returnedTable;
    if (execResult.return_count() > 0 && execResult.get_type() == sol::type::table)
    {
        returnedTable = execResult.get<sol::table>();
    }

    PushOrCreateCachedEntityTable(state, "scriptCache", "_byScriptPath");
    lua_pushlstring(state, cacheKey.data(), cacheKey.size());
    if (returnedTable.has_value())
    {
        sol::stack::push(state, *returnedTable);
    }
    else
    {
        env.push();
    }
    lua_settable(state, -3);
    lua_pop(state, 1);

    InstallDefaultActionHook(state, cacheKey);

    LuaHostStatus hookStatus =
        CallBahamutMemberStringFunction(impl_->state, "module", "_onScriptCached", cacheKey);
    if (!hookStatus.Succeeded())
    {
        std::fprintf(
            stderr,
            "lua: module override hook failed for %s: %s\n",
            cacheKey.c_str(),
            hookStatus.message.c_str());
    }

    return {};
}

namespace
{

// Resolves dotted string keys and bracketed integer keys. Misses return nil.
sol::object ResolveDottedGlobal(sol::state& state, std::string_view path)
{
    auto stepInto = [](sol::object& current, std::string_view key, bool integerKey)
    {
        if (!current.is<sol::table>())
        {
            current = sol::object();
            return;
        }
        sol::table table = current.as<sol::table>();
        if (integerKey)
        {
            lua_Integer intKey = 0;
            auto [ptr, ec]     = std::from_chars(
                key.data(), key.data() + key.size(), intKey);
            if (ec != std::errc{} || ptr != key.data() + key.size())
            {
                current = sol::object();
                return;
            }
            current = table[intKey];
        }
        else
        {
            current = table[std::string(key)];
        }
    };

    sol::object       current = sol::nil;
    std::size_t       offset  = 0;
    const std::size_t size    = path.size();
    bool              first   = true;

    while (offset < size)
    {
        if (path[offset] == '[')
        {
            const std::size_t end = path.find(']', offset);
            if (end == std::string_view::npos)
            {
                return sol::nil;
            }
            std::string_view key = path.substr(offset + 1, end - offset - 1);
            if (first)
            {
                return sol::nil;
            }
            stepInto(current, key, true);
            offset = end + 1;
            if (offset < size && path[offset] == '.')
            {
                ++offset;
            }
            continue;
        }

        const std::size_t dot = path.find_first_of(".[", offset);
        std::string_view  key = (dot == std::string_view::npos)
                                    ? path.substr(offset)
                                    : path.substr(offset, dot - offset);
        if (first)
        {
            current = state[std::string(key)];
            first   = false;
        }
        else
        {
            stepInto(current, key, false);
        }
        if (dot == std::string_view::npos)
        {
            return current;
        }
        offset = (path[dot] == '.') ? dot + 1 : dot;
    }

    return current;
}

} // namespace

std::optional<double> LuaHost::GetGlobalNumber(std::string_view globalName) const
{
    sol::object value = ResolveDottedGlobal(impl_->state, globalName);
    if (!value.is<double>())
    {
        return std::nullopt;
    }

    return value.as<double>();
}

std::optional<bool> LuaHost::GetGlobalBoolean(std::string_view globalName) const
{
    sol::object value = ResolveDottedGlobal(impl_->state, globalName);
    if (!value.is<bool>())
    {
        return std::nullopt;
    }

    return value.as<bool>();
}

std::optional<std::string> LuaHost::GetGlobalString(std::string_view globalName) const
{
    sol::object value = ResolveDottedGlobal(impl_->state, globalName);
    if (!value.is<std::string>())
    {
        return std::nullopt;
    }

    return value.as<std::string>();
}

LuaCoroutineResult LuaHost::StartGlobalCoroutine(
    std::string_view                     functionName,
    std::span<const LuaCallbackArgument> arguments)
{
    sol::object value = impl_->state[std::string(functionName)];
    if (!value.is<sol::function>())
    {
        return MakeCoroutineFailure(LuaHostError::MissingGlobal, "Lua global function is missing");
    }

    return StartCoroutineAndReadArgumentTable(value.as<sol::function>(), arguments, arguments.size(), {});
}

LuaCoroutineResult LuaHost::StartCoroutineAndReadArgumentTable(
    const sol::function&                 function,
    std::span<const LuaCallbackArgument> arguments,
    std::size_t                          argumentIndex,
    std::span<const std::string_view>    numberFieldNames,
    std::optional<std::size_t>           callbackRootArgumentIndex)
{
    if (arguments.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    {
        return MakeCoroutineFailure(
            LuaHostError::CoroutineCreateFailed,
            "Too many Lua coroutine arguments");
    }

    if (argumentIndex < arguments.size() && numberFieldNames.size() > static_cast<std::size_t>(
                                                                          std::numeric_limits<int>::max()))
    {
        return MakeCoroutineFailure(
            LuaHostError::CoroutineCreateFailed,
            "Too many Lua coroutine table fields");
    }

    lua_State* state       = impl_->state.lua_state();
    const int  originalTop = lua_gettop(state);
    ClearGlobalRecordedCalls(state);

    if (!PushCallableFunction(state, function))
    {
        lua_settop(state, originalTop);
        return MakeCoroutineFailure(LuaHostError::MissingGlobal, "Lua hook function is missing");
    }

    lua_State*                       thread = lua_newthread(state);
    LuaHost::Impl::RetainedCoroutine retained;
    retained.resolverSlot               = impl_->handles.CreateResolverSlot();
    retained.ownership.scriptGeneration = impl_->scriptGeneration;
    retained.threadRef                  = luaL_ref(state, LUA_REGISTRYINDEX);
    lua_xmove(state, thread, 1);
    ActiveResolverSlotGuard activeResolverSlot(impl_->handles, retained.resolverSlot);

    for (std::size_t index = 0; index < arguments.size(); ++index)
    {
        LuaCallbackArgument argument = arguments[index];
        if (argument.type == LuaCallbackArgumentType::Handle && !argument.handleResolverSlot)
        {
            argument.handleResolverSlot = retained.resolverSlot;
        }
        int callbackRootTableIndex = 0;
        if (callbackRootArgumentIndex.has_value() &&
            index > *callbackRootArgumentIndex &&
            *callbackRootArgumentIndex < arguments.size() &&
            arguments[*callbackRootArgumentIndex].type == LuaCallbackArgumentType::Table)
        {
            // The coroutine stack keeps its function at index 1, followed by
            // the positional arguments. Share the selected table root so
            // callbacks from sibling arguments remain in call order.
            callbackRootTableIndex = static_cast<int>(*callbackRootArgumentIndex + 2);
        }
        PushCallbackArgument(thread, argument, callbackRootTableIndex);
        if (index == argumentIndex && lua_istable(thread, -1) != 0)
        {
            lua_pushvalue(thread, -1);
            lua_xmove(thread, state, 1);
            retained.argumentTableRef = luaL_ref(state, LUA_REGISTRYINDEX);
            retained.numberFieldNames.reserve(numberFieldNames.size());
            for (std::string_view fieldName : numberFieldNames)
            {
                retained.numberFieldNames.emplace_back(fieldName);
            }
        }
    }

    const int          status = lua_resume(thread, nullptr, static_cast<int>(arguments.size()));
    LuaCoroutineResult result = ReadCoroutineResume(thread, status);
    impl_->AppendCoroutineRecordedState(result, retained);
    if (!result.Succeeded() || result.completed)
    {
        impl_->ReleaseCoroutineRefs(retained);
        lua_settop(state, originalTop);
        return result;
    }

    const std::uint64_t coroutineId = impl_->nextCoroutineId++;
    impl_->coroutineRefs.emplace(coroutineId, retained);
    impl_->handles.RegisterCoroutine(coroutineId, retained.resolverSlot, retained.ownership);
    result.coroutineId = coroutineId;
    lua_settop(state, originalTop);
    return result;
}

LuaCoroutineResult LuaHost::ResumeCoroutine(
    std::uint64_t                        coroutineId,
    std::span<const LuaCallbackArgument> arguments)
{
    return ResumeCoroutineChecked(coroutineId, arguments, nullptr);
}

LuaCoroutineResult LuaHost::ResumeCoroutine(
    std::uint64_t                        coroutineId,
    std::span<const LuaCallbackArgument> arguments,
    const LuaCoroutineOwnership&         owner)
{
    return ResumeCoroutineChecked(coroutineId, arguments, &owner);
}

LuaCoroutineResult LuaHost::ResumeCoroutineChecked(
    std::uint64_t                        coroutineId,
    std::span<const LuaCallbackArgument> arguments,
    const LuaCoroutineOwnership*         owner)
{
    if (arguments.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    {
        return MakeCoroutineFailure(
            LuaHostError::CoroutineFailed,
            "Too many Lua coroutine resume arguments");
    }

    const auto found = impl_->coroutineRefs.find(coroutineId);
    if (found == impl_->coroutineRefs.end())
    {
        return MakeCoroutineFailure(LuaHostError::CoroutineFailed, "Lua coroutine is missing");
    }

    std::string validationMessage;
    if (!impl_->handles.ValidateResume(
            coroutineId, owner, impl_->scriptGeneration, validationMessage))
    {
        return MakeCoroutineFailure(LuaHostError::CoroutineFailed, validationMessage);
    }

    lua_State* state       = impl_->state.lua_state();
    const int  originalTop = lua_gettop(state);
    ClearGlobalRecordedCalls(state);
    lua_rawgeti(state, LUA_REGISTRYINDEX, found->second.threadRef);
    lua_State* thread = lua_tothread(state, -1);
    lua_pop(state, 1);
    if (thread == nullptr)
    {
        impl_->ReleaseCoroutineRefs(found->second);
        impl_->handles.UnregisterCoroutine(coroutineId);
        impl_->coroutineRefs.erase(found);
        lua_settop(state, originalTop);
        return MakeCoroutineFailure(LuaHostError::CoroutineFailed, "Lua coroutine ref is invalid");
    }

    ActiveResolverSlotGuard activeResolverSlot(impl_->handles, found->second.resolverSlot);
    lua_settop(thread, 0);
    for (const LuaCallbackArgument& argument : arguments)
    {
        LuaCallbackArgument resumedArgument = argument;
        if (resumedArgument.type == LuaCallbackArgumentType::Handle &&
            !resumedArgument.handleResolverSlot)
        {
            resumedArgument.handleResolverSlot = found->second.resolverSlot;
        }
        PushCallbackArgument(thread, resumedArgument);
    }

    const int          status = lua_resume(thread, nullptr, static_cast<int>(arguments.size()));
    LuaCoroutineResult result = ReadCoroutineResume(thread, status);
    impl_->AppendCoroutineRecordedState(result, found->second);
    if (!result.Succeeded() || result.completed)
    {
        impl_->ReleaseCoroutineRefs(found->second);
        impl_->handles.UnregisterCoroutine(coroutineId);
        impl_->coroutineRefs.erase(found);
        lua_settop(state, originalTop);
        return result;
    }

    result.coroutineId = coroutineId;
    lua_settop(state, originalTop);
    return result;
}

bool LuaHost::HasCoroutine(std::uint64_t coroutineId) const
{
    return impl_->coroutineRefs.find(coroutineId) != impl_->coroutineRefs.end();
}

LuaHostStatus LuaHost::ReleaseCoroutine(std::uint64_t coroutineId)
{
    const auto found = impl_->coroutineRefs.find(coroutineId);
    if (found == impl_->coroutineRefs.end())
    {
        return { LuaHostError::CoroutineFailed, LuaScriptResolveError::None, "Lua coroutine is missing" };
    }

    impl_->ReleaseCoroutineRefs(found->second);
    impl_->handles.UnregisterCoroutine(coroutineId);
    impl_->coroutineRefs.erase(found);
    return {};
}

LuaHostStatus LuaHost::SetCoroutineOwnership(
    std::uint64_t                coroutineId,
    const LuaCoroutineOwnership& owner)
{
    const auto found = impl_->coroutineRefs.find(coroutineId);
    if (found == impl_->coroutineRefs.end())
    {
        return { LuaHostError::CoroutineFailed, LuaScriptResolveError::None, "Lua coroutine is missing" };
    }

    // Script generation is assigned when the coroutine is created and is
    // owned by the host. Callers update the domain ownership fields without
    // having to copy this internal lifecycle value back into the struct.
    LuaCoroutineOwnership updatedOwner = owner;
    if (updatedOwner.scriptGeneration == 0)
    {
        updatedOwner.scriptGeneration = found->second.ownership.scriptGeneration;
    }
    if (found == impl_->coroutineRefs.end() ||
        !impl_->handles.SetCoroutineOwnership(coroutineId, updatedOwner))
    {
        return { LuaHostError::CoroutineFailed, LuaScriptResolveError::None, "Lua coroutine is missing" };
    }
    found->second.ownership = updatedOwner;
    return {};
}

LuaHostStatus LuaHost::SetCoroutineResolver(
    std::uint64_t                            coroutineId,
    std::shared_ptr<const LuaHandleResolver> resolver)
{
    const auto found = impl_->coroutineRefs.find(coroutineId);
    if (found == impl_->coroutineRefs.end() || !found->second.resolverSlot)
    {
        return { LuaHostError::CoroutineFailed, LuaScriptResolveError::None, "Lua coroutine is missing" };
    }
    if (!impl_->handles.SetCoroutineResolver(coroutineId, std::move(resolver)))
    {
        return { LuaHostError::CoroutineFailed, LuaScriptResolveError::None, "Lua coroutine is missing" };
    }
    return {};
}

LuaHostStatus LuaHost::SetCoroutineResolverChecked(
    std::uint64_t                            coroutineId,
    std::shared_ptr<const LuaHandleResolver> resolver,
    const LuaCoroutineOwnership*             owner)
{
    std::string validationMessage;
    if (!impl_->handles.ValidateResume(
            coroutineId, owner, impl_->scriptGeneration, validationMessage))
    {
        return { LuaHostError::CoroutineFailed, LuaScriptResolveError::None, validationMessage };
    }
    if (!impl_->handles.SetCoroutineResolver(coroutineId, std::move(resolver)))
    {
        return { LuaHostError::CoroutineFailed, LuaScriptResolveError::None, "Lua coroutine is missing" };
    }
    return {};
}

std::optional<LuaCoroutineOwnership> LuaHost::CoroutineOwnership(
    std::uint64_t coroutineId) const
{
    const auto found = impl_->coroutineRefs.find(coroutineId);
    return found == impl_->coroutineRefs.end()
               ? std::nullopt
               : std::optional<LuaCoroutineOwnership>(found->second.ownership);
}

std::size_t LuaHost::CancelCoroutinesBeforeGeneration(
    std::uint64_t                                        generation,
    std::function<void(std::uint64_t, std::string_view)> callback)
{
    if (generation <= impl_->scriptGeneration)
    {
        return 0;
    }
    impl_->scriptGeneration = generation;
    const std::size_t count = impl_->handles.CancelCoroutinesBeforeGeneration(
        generation,
        [&](std::uint64_t id, std::string_view message)
        {
            const auto found = impl_->coroutineRefs.find(id);
            if (found != impl_->coroutineRefs.end())
            {
                impl_->ReleaseCoroutineRefs(found->second);
                impl_->coroutineRefs.erase(found);
            }
            if (callback)
            {
                callback(id, message);
            }
        });
    return count;
}

std::uint64_t LuaHost::ScriptGeneration() const
{
    return impl_->scriptGeneration;
}

} // namespace bahamut::lua
