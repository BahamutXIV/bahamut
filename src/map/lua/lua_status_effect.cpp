#include "lua_status_effect.h"

#include "data/enums/modifier.h"
#include "data/enums/status_effect.h"
#include "lua_binding_arguments.h"
#include "mob/mob_state.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

inline constexpr std::string_view kEffectScriptDirectory = "effects";

const bahamut::StatusScript* FindStatusScriptByFullId(const std::uint32_t fullId)
{
    const auto found =
        std::find_if(bahamut::kStatusScripts.begin(), bahamut::kStatusScripts.end(), [fullId](const bahamut::StatusScript& script)
                     {
                         return script.id == fullId;
                     });
    return found == bahamut::kStatusScripts.end() ? nullptr : &*found;
}

const bahamut::StatusScript* FindStatusScript(const EffectId id)
{
    // Runtime effect ids subtract 200000 from xtx_status storage ids.
    return FindStatusScriptByFullId(ToRawEffectId(id) + kCharacterStatusEffectIdBase);
}

constexpr std::string_view kDamageTakenHookName = "onDamageTaken";

constexpr std::uint32_t kMaxSignedRequestValue =
    static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());

bool IsMissingScript(const lua::LuaHostStatus& status)
{
    return status.error == lua::LuaHostError::ScriptResolveFailed &&
           status.resolveError == lua::LuaScriptResolveError::NotFound;
}

// Empty when the id declares no damage_taken hook.
std::string DamageTakenLeafPath(const std::uint32_t fullStatusId)
{
    const auto found = std::find_if(
        bahamut::kDamageTakenHooks.begin(),
        bahamut::kDamageTakenHooks.end(),
        [fullStatusId](const bahamut::StatusDamageTakenHook& declared)
        {
            return declared.id == fullStatusId;
        });
    if (found == bahamut::kDamageTakenHooks.end())
    {
        return {};
    }
    std::string path(kEffectScriptDirectory);
    path.push_back('/');
    path.append(found->name);
    return path;
}

// Reads one recorded call; nullopt when its name, arity or values are refused.
std::optional<DamageTakenRequest> ReadDamageTakenRequest(const lua::LuaCallbackTableRecordedCall& call)
{
    const std::vector<lua::LuaCallbackArgument>& args = call.arguments;
    DamageTakenRequest                           request;
    if (call.name == "removeHolder")
    {
        if (!args.empty())
        {
            return std::nullopt;
        }
        request.kind = DamageTakenRequestKind::RemoveHolder;
        return request;
    }
    if (call.name == "restoreMp")
    {
        if (args.size() != 2U || args[1].type != lua::LuaCallbackArgumentType::Boolean)
        {
            return std::nullopt;
        }
        const std::optional<std::uint32_t> amount = ReadUnsignedNumberArgument<std::uint32_t>(args, 0U);
        if (!amount.has_value())
        {
            return std::nullopt;
        }
        request.kind         = DamageTakenRequestKind::RestoreMp;
        request.value        = *amount;
        request.showRecovery = args[1].boolValue;
        if (!request.showRecovery && request.value > kMaxSignedRequestValue)
        {
            return std::nullopt;
        }
        return request;
    }
    if (args.size() != 1U)
    {
        return std::nullopt;
    }
    const std::optional<std::uint32_t> amount = ReadUnsignedNumberArgument<std::uint32_t>(args, 0U);
    if (!amount.has_value())
    {
        return std::nullopt;
    }
    request.value = *amount;
    if (call.name == "setAmount")
    {
        request.kind = DamageTakenRequestKind::SetAmount;
    }
    else if (call.name == "healHp")
    {
        request.kind = DamageTakenRequestKind::HealHp;
    }
    else if (call.name == "setShieldPool")
    {
        request.kind = DamageTakenRequestKind::SetShieldPool;
        if (request.value > kMaxSignedRequestValue)
        {
            return std::nullopt;
        }
    }
    else if (call.name == "requestCounter")
    {
        request.kind = DamageTakenRequestKind::RequestCounter;
        if (request.value == 0U)
        {
            return std::nullopt;
        }
    }
    else
    {
        return std::nullopt;
    }
    return request;
}

// Reads one recorded owner call of a mob modifier hook; nullopt when its name,
// arity or values are refused.
std::optional<MobModifierRequest> ReadMobModifierRequest(const lua::LuaCallbackTableRecordedCall& call)
{
    const std::vector<lua::LuaCallbackArgument>& args = call.arguments;
    MobModifierRequest                           request;
    if (call.name == "addMod" || call.name == "subtractMod" || call.name == "setMod")
    {
        if (args.size() != 2U)
        {
            return std::nullopt;
        }
        const std::optional<std::uint32_t> modifierId = ReadUnsignedNumberArgument<std::uint32_t>(args, 0U);
        const std::optional<std::int32_t>  amount     = ReadSignedNumberArgument<std::int32_t>(args, 1U);
        if (!modifierId.has_value() || !amount.has_value() || *modifierId > bahamut::kDamageTakenUpModifierId)
        {
            return std::nullopt;
        }
        if (call.name == "setMod")
        {
            request.op    = MobModifierOp::AssignModifier;
            request.id    = *modifierId;
            request.delta = *amount;
            return request;
        }
        const std::int64_t delta = call.name == "subtractMod" ? -static_cast<std::int64_t>(*amount) : static_cast<std::int64_t>(*amount);
        if (delta > std::numeric_limits<std::int32_t>::max())
        {
            return std::nullopt;
        }
        request.op    = MobModifierOp::AddModifier;
        request.id    = *modifierId;
        request.delta = static_cast<std::int32_t>(delta);
        return request;
    }
    if (call.name == "lockEnmity")
    {
        const std::optional<std::uint32_t> actorId = ReadUnsignedNumberArgument<std::uint32_t>(args, 0U);
        if (args.size() != 1U || !actorId.has_value())
        {
            return std::nullopt;
        }
        request.op = MobModifierOp::LockEnmity;
        request.id = *actorId;
        return request;
    }
    if (call.name == "clearEnmityLock" && args.empty())
    {
        request.op = MobModifierOp::ClearEnmityLock;
        return request;
    }
    return std::nullopt;
}

// The hook names a mob holder runs: the leaf's mob-specific pair first.
constexpr std::array<std::string_view, 2> kMobGainHookNames = { "onMobGain", "onGain" };
constexpr std::array<std::string_view, 2> kMobLoseHookNames = { "onMobLose", "onLose" };

sol::function ResolveMobModifierHook(
    lua::LuaHost&                          host,
    const std::string&                     path,
    const std::array<std::string_view, 2>& names)
{
    for (const std::string_view name : names)
    {
        sol::function hook = host.ResolveFunctionFromScriptCache(path, name);
        if (hook.valid())
        {
            return hook;
        }
    }
    return {};
}

// A leaf names its owner first, so the call goes through a closure that puts
// the recording root ahead of the owner; owner calls then record with dot
// syntax, in the order the hook made them.
constexpr std::string_view kMobHookTrampoline =
    "local hook = ...\n"
    "return function(root, owner, effect, container) return hook(owner, effect, container) end";

} // namespace

bahamut::lua::LuaCallbackArgument MakeStatusEffectArgument(const StatusEffect& effect)
{
    std::vector<bahamut::lua::LuaCallbackTableField> fields = {
        bahamut::lua::LuaCallbackTableField::Number(
            "id",
            static_cast<double>(ToRawEffectId(effect.id))),
        bahamut::lua::LuaCallbackTableField::Number(
            "magnitude",
            static_cast<double>(effect.magnitude)),
        bahamut::lua::LuaCallbackTableField::Number(
            "tier",
            static_cast<double>(effect.tier)),
        bahamut::lua::LuaCallbackTableField::Number(
            "tickCount",
            static_cast<double>(effect.tickCount)),
        bahamut::lua::LuaCallbackTableField::Number(
            "sourceActorId",
            static_cast<double>(effect.sourceActorId)),
    };

    return bahamut::lua::LuaCallbackArgument::Table(
        std::move(fields),
        std::vector<bahamut::lua::LuaCallbackTableFunction>{});
}

std::string LookupEffectScriptName(const EffectId id)
{
    const bahamut::StatusScript* script = FindStatusScript(id);
    return script == nullptr ? std::string() : std::string(script->name);
}

bool RunsModifierHooks(const EffectId id)
{
    const bahamut::StatusScript* script = FindStatusScript(id);
    return script != nullptr && script->modifierHooks;
}

bool RunsReplaceHooks(const EffectId id)
{
    const bahamut::StatusScript* script = FindStatusScript(id);
    return script != nullptr && script->modifierHooks && script->replaceHooks;
}

std::string BuildEffectScriptPath(const EffectId id)
{
    const std::string name = LookupEffectScriptName(id);
    if (name.empty())
    {
        return {};
    }
    std::string path(kEffectScriptDirectory);
    path.push_back('/');
    path.append(name);
    return path;
}

DamageTakenOutcome EvaluateDamageTakenHook(
    lua::LuaHost&         host,
    const std::uint32_t   fullStatusId,
    const StatusEffect&   effect,
    const DamageTakenHit& hit)
{
    DamageTakenOutcome outcome;
    outcome.scriptGeneration = host.ScriptGeneration();
    const std::string path   = DamageTakenLeafPath(fullStatusId);
    if (path.empty())
    {
        return outcome;
    }
    const auto loaded = host.LoadScriptCached(path);
    if (!loaded.Succeeded())
    {
        if (!IsMissingScript(loaded))
        {
            outcome.status  = DamageTakenStatus::Failed;
            outcome.message = loaded.message;
        }
        return outcome;
    }
    const sol::function hook = host.ResolveFunctionFromScriptCache(path, kDamageTakenHookName);
    if (!hook.valid())
    {
        return outcome;
    }

    // The effect table is the shared recording root, so the recorded calls
    // keep the order the hook made them in.
    const std::array<lua::LuaCallbackArgument, 3> arguments = {
        MakeStatusEffectArgument(effect),
        lua::LuaCallbackArgument::Table(
            { lua::LuaCallbackTableField::Number("amount", static_cast<double>(hit.amount)),
              lua::LuaCallbackTableField::Boolean("physical", hit.physical),
              lua::LuaCallbackTableField::Boolean("retaliates", hit.retaliates),
              lua::LuaCallbackTableField::Number("shieldPool", static_cast<double>(hit.shieldPool)) },
            {}),
        lua::LuaCallbackArgument::Table(
            {},
            { lua::LuaCallbackTableFunction::RecordCall("setAmount"),
              lua::LuaCallbackTableFunction::RecordCall("removeHolder"),
              lua::LuaCallbackTableFunction::RecordCall("healHp"),
              lua::LuaCallbackTableFunction::RecordCall("restoreMp"),
              lua::LuaCallbackTableFunction::RecordCall("setShieldPool"),
              lua::LuaCallbackTableFunction::RecordCall("requestCounter") })
    };
    const auto call = host.StartCoroutineAndReadArgumentTable(hook, arguments, 0U, {}, 0U);
    if (!call.Succeeded() || !call.completed)
    {
        if (call.coroutineId != 0U)
        {
            static_cast<void>(host.ReleaseCoroutine(call.coroutineId));
        }
        outcome.status  = DamageTakenStatus::Failed;
        outcome.message = call.Succeeded() ? "hook did not finish" : call.message;
        return outcome;
    }

    std::uint32_t seenKinds = 0U;
    for (const auto& recorded : call.recordedCalls)
    {
        const std::optional<DamageTakenRequest> request = ReadDamageTakenRequest(recorded);
        const std::uint32_t                     bit =
            request.has_value() ? 1U << static_cast<std::uint32_t>(request->kind) : 0U;
        if (!request.has_value() || (seenKinds & bit) != 0U)
        {
            outcome.status  = DamageTakenStatus::Failed;
            outcome.message = "malformed request: " + recorded.name;
            outcome.requests.clear();
            return outcome;
        }
        seenKinds |= bit;
        outcome.requests.push_back(*request);
    }
    outcome.status = DamageTakenStatus::Ran;
    return outcome;
}

bool RunsMobModifierHooks(const std::uint32_t fullStatusId)
{
    const bahamut::StatusScript* script = FindStatusScriptByFullId(fullStatusId);
    return script != nullptr && script->mobModifierHooks;
}

MobModifierOutcome EvaluateMobModifierHook(
    lua::LuaHost&       host,
    const std::uint32_t fullStatusId,
    const MobState&     mob,
    const StatusEffect& effect,
    const bool          gain)
{
    MobModifierOutcome outcome;
    outcome.scriptGeneration                  = host.ScriptGeneration();
    const bahamut::StatusScript* const script = FindStatusScriptByFullId(fullStatusId);
    if (script == nullptr || !script->mobModifierHooks)
    {
        return outcome;
    }
    std::string path(kEffectScriptDirectory);
    path.push_back('/');
    path.append(script->name);
    const auto loaded = host.LoadScriptCached(path);
    if (!loaded.Succeeded())
    {
        if (!IsMissingScript(loaded))
        {
            outcome.status  = MobModifierStatus::Failed;
            outcome.message = loaded.message;
        }
        return outcome;
    }
    const sol::function hook = ResolveMobModifierHook(host, path, gain ? kMobGainHookNames : kMobLoseHookNames);
    if (!hook.valid())
    {
        return outcome;
    }

    sol::state_view  luaState(host.RawState());
    sol::load_result loadedTrampoline = luaState.load(std::string(kMobHookTrampoline));
    if (!loadedTrampoline.valid())
    {
        outcome.status  = MobModifierStatus::Failed;
        outcome.message = "mob hook trampoline did not load";
        return outcome;
    }
    sol::protected_function        wrap    = loadedTrampoline;
    sol::protected_function_result wrapped = wrap(hook);
    if (!wrapped.valid())
    {
        outcome.status  = MobModifierStatus::Failed;
        outcome.message = "mob hook trampoline did not run";
        return outcome;
    }
    const sol::function runner = wrapped.get<sol::function>();

    // The hook reads the modifier map as it was when the hook started. An id
    // past the largest held reads 0, and a write accepts only defined ids, so
    // the snapshot covers every id a hook can touch.
    std::uint32_t highestHeld = 0U;
    for (const auto& entry : mob.mobModifiers)
    {
        if (entry.first <= bahamut::kDamageTakenUpModifierId)
        {
            highestHeld = std::max(highestHeld, entry.first);
        }
    }
    std::vector<std::int32_t> modifiers(static_cast<std::size_t>(highestHeld) + 1U, 0);
    for (const auto& [id, value] : mob.mobModifiers)
    {
        if (id <= highestHeld)
        {
            modifiers[id] = value;
        }
    }
    // A 32-bit modifier cannot hold more, so the hook sees the clamped value.
    StatusEffect clamped                    = effect;
    clamped.magnitude                       = std::min<std::uint64_t>(effect.magnitude, static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()));
    lua::LuaCallbackArgument effectArgument = MakeStatusEffectArgument(clamped);
    effectArgument.tableFunctions.push_back(lua::LuaCallbackTableFunction::Number("getMagnitude", static_cast<double>(clamped.magnitude)));
    effectArgument.tableFunctions.push_back(lua::LuaCallbackTableFunction::Number("getTier", static_cast<double>(clamped.tier)));
    effectArgument.tableFunctions.push_back(lua::LuaCallbackTableFunction::Number("getSource", static_cast<double>(clamped.sourceActorId)));

    const std::array<lua::LuaCallbackArgument, 4> arguments = {
        lua::LuaCallbackArgument::Table({}, {}),
        lua::LuaCallbackArgument::Table(
            {},
            { lua::LuaCallbackTableFunction::NumberForNumberArgumentMap("getMod", std::move(modifiers)),
              lua::LuaCallbackTableFunction::RecordCall("addMod"),
              lua::LuaCallbackTableFunction::RecordCall("subtractMod"),
              lua::LuaCallbackTableFunction::RecordCall("setMod"),
              lua::LuaCallbackTableFunction::RecordCall("lockEnmity"),
              lua::LuaCallbackTableFunction::RecordCall("clearEnmityLock") }),
        std::move(effectArgument),
        lua::LuaCallbackArgument::Table({}, {})
    };
    const auto call = host.StartCoroutineAndReadArgumentTable(runner, arguments, 0U, {}, 0U);
    if (!call.Succeeded() || !call.completed)
    {
        if (call.coroutineId != 0U)
        {
            static_cast<void>(host.ReleaseCoroutine(call.coroutineId));
        }
        outcome.status  = MobModifierStatus::Failed;
        outcome.message = call.Succeeded() ? "hook did not finish" : call.message;
        return outcome;
    }
    for (const auto& recorded : call.recordedCalls)
    {
        const std::optional<MobModifierRequest> request = ReadMobModifierRequest(recorded);
        if (!request.has_value())
        {
            outcome.status  = MobModifierStatus::Failed;
            outcome.message = "malformed request: " + recorded.name;
            outcome.requests.clear();
            return outcome;
        }
        outcome.requests.push_back(*request);
    }
    outcome.status = MobModifierStatus::Ran;
    return outcome;
}

std::vector<std::string> FindMissingMobModifierHooks(lua::LuaHost& host)
{
    std::vector<std::string> missing;
    for (const bahamut::StatusScript& script : bahamut::kStatusScripts)
    {
        if (!script.mobModifierHooks)
        {
            continue;
        }
        std::string path(kEffectScriptDirectory);
        path.push_back('/');
        path.append(script.name);
        const auto loaded = host.LoadScriptCached(path);
        if (!loaded.Succeeded() ||
            !ResolveMobModifierHook(host, path, kMobGainHookNames).valid() ||
            !ResolveMobModifierHook(host, path, kMobLoseHookNames).valid())
        {
            missing.push_back(path);
        }
    }
    return missing;
}

std::vector<std::string> FindMissingDamageTakenHooks(lua::LuaHost& host)
{
    std::vector<std::string> missing;
    for (const bahamut::StatusDamageTakenHook& declared : bahamut::kDamageTakenHooks)
    {
        const std::string path   = DamageTakenLeafPath(declared.id);
        const auto        loaded = host.LoadScriptCached(path);
        if (!loaded.Succeeded() || !host.ResolveFunctionFromScriptCache(path, kDamageTakenHookName).valid())
        {
            missing.push_back(path);
        }
    }
    return missing;
}

} // namespace bahamut::map
