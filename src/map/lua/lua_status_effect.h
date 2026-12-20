#pragma once

#include "lua/lua_host.h"

#include "actor/status_effect.h"

#include <cstdint>
#include <string>
#include <vector>

namespace bahamut::map
{

struct MobState;

// What a damage-taken hook reads about one landed hit. amount is the damage
// at the moment the hook runs; shieldPool is the holder's shield modifier.
struct DamageTakenHit
{
    std::uint32_t amount     = 0U;
    bool          physical   = false;
    bool          retaliates = false;
    std::int32_t  shieldPool = 0;
};

enum class DamageTakenRequestKind : std::uint8_t
{
    SetAmount,
    RemoveHolder,
    HealHp,
    RestoreMp,
    SetShieldPool,
    RequestCounter,
};

// One validated request a hook recorded; value and showRecovery apply to the
// kinds that take them.
struct DamageTakenRequest
{
    DamageTakenRequestKind kind         = DamageTakenRequestKind::SetAmount;
    std::uint32_t          value        = 0U;
    bool                   showRecovery = false;
};

enum class DamageTakenStatus : std::uint8_t
{
    Absent,
    Failed,
    Ran,
};

// Absent means no leaf or no hook; Failed carries a message and no requests.
// scriptGeneration is the host's script generation when the hook ran.
struct DamageTakenOutcome
{
    DamageTakenStatus               status           = DamageTakenStatus::Absent;
    std::uint64_t                   scriptGeneration = 0U;
    std::vector<DamageTakenRequest> requests;
    std::string                     message;
};

enum class MobModifierOp : std::uint8_t
{
    AddModifier,
    AssignModifier,
    LockEnmity,
    ClearEnmityLock,
};

// One validated call a mob holder's onGain or onLose hook recorded. AddModifier
// carries the modifier id and the signed change (subtractMod arrives negated);
// AssignModifier carries the id and the value the modifier is set to; LockEnmity
// carries the actor id to lock to.
struct MobModifierRequest
{
    MobModifierOp op    = MobModifierOp::AddModifier;
    std::uint32_t id    = 0U;
    std::int32_t  delta = 0;
};

enum class MobModifierStatus : std::uint8_t
{
    Absent,
    Failed,
    Ran,
};

// Absent means no leaf, no hook or an undeclared status; Failed carries a
// message and no requests. scriptGeneration is the host's script generation
// when the hook ran.
struct MobModifierOutcome
{
    MobModifierStatus               status           = MobModifierStatus::Absent;
    std::uint64_t                   scriptGeneration = 0U;
    std::vector<MobModifierRequest> requests;
    std::string                     message;
};

[[nodiscard]] bahamut::lua::LuaCallbackArgument MakeStatusEffectArgument(
    const StatusEffect& effect);

[[nodiscard]] std::string LookupEffectScriptName(EffectId id);

// True for a status whose effect leaf declares `script: modifier`, so its
// onGain and onLose run when a player gains or loses it.
[[nodiscard]] bool RunsModifierHooks(EffectId id);

// True when those hooks also run as the status is swapped in or out by a
// replacement, for statuses whose modifiers were always applied there.
[[nodiscard]] bool RunsReplaceHooks(EffectId id);

[[nodiscard]] std::string BuildEffectScriptPath(EffectId id);

// Runs the onDamageTaken(effect, hit, requests) hook of the leaf for a full
// status id and returns the requests it recorded, all validated or none.
[[nodiscard]] DamageTakenOutcome EvaluateDamageTakenHook(
    lua::LuaHost&         host,
    std::uint32_t         fullStatusId,
    const StatusEffect&   effect,
    const DamageTakenHit& hit);

// Names every declared damage-taken status whose leaf or hook is missing.
[[nodiscard]] std::vector<std::string> FindMissingDamageTakenHooks(lua::LuaHost& host);

// True for a status whose catalog row declares `script: modifier` with the
// mob holder, so a mob runs its modifier hooks on every gain and loss.
[[nodiscard]] bool RunsMobModifierHooks(std::uint32_t fullStatusId);

// Runs the onGain or onLose hook of the leaf for a mob holder, preferring a
// leaf's onMobGain or onMobLose. The hook sees the mob's modifier map through
// owner.getMod and records owner.addMod, owner.subtractMod, owner.setMod,
// owner.lockEnmity and owner.clearEnmityLock; modifier ids past the last
// defined one fail the hook. The effect carries the magnitude clamped to 32
// bits. Any other owner call fails the hook. All requests are validated or none.
[[nodiscard]] MobModifierOutcome EvaluateMobModifierHook(
    lua::LuaHost&       host,
    std::uint32_t       fullStatusId,
    const MobState&     mob,
    const StatusEffect& effect,
    bool                gain);

// Names every declared mob-holder status whose leaf lacks a gain or loss hook.
[[nodiscard]] std::vector<std::string> FindMissingMobModifierHooks(lua::LuaHost& host);

} // namespace bahamut::map
