---@meta
-----------------------------------
-- Spec: Status-Effect Callbacks
-- Bahamut returned-table contracts for status-effect scripts.
-----------------------------------

---@alias BahamutStatusScriptRecord BahamutStatusArgument|BahamutStatusRecord

---@class BahamutDamageTakenHit
---@field amount integer Damage at the moment the hook runs.
---@field physical boolean False for spells and damage-over-time pulses.
---@field retaliates boolean True when retaliation is allowed and the attacker is a mob.
---@field shieldPool integer The holder's shield modifier.

---Requests a damage-taken hook records. The runtime validates all of them,
---then performs them in order; a hook that errors contributes none.
---@class BahamutDamageTakenRequests
---@field setAmount fun(amount: integer) Replace the damage amount.
---@field removeHolder fun() Remove the status that holds the hook.
---@field healHp fun(amount: integer) Heal HP, clamped to maximum HP.
---@field restoreMp fun(amount: integer, showRecovery: boolean) Restore MP, with the recovery row when showRecovery.
---@field setShieldPool fun(amount: integer) Set the shield pool and the holder's magnitude.
---@field requestCounter fun(amount: integer) Counter the attacker after both phases, before the holder's damage is applied.

---@class BahamutStatusScript
---@field onGain fun(owner: BahamutActionActor, effect: BahamutStatusScriptRecord, actionContainer: BahamutActionContainer)
---@field onLose fun(owner: BahamutActionActor, effect: BahamutStatusScriptRecord, actionContainer: BahamutActionContainer)
---@field onTick fun(owner: BahamutActionActor, effect: BahamutStatusScriptRecord, actionContainer: BahamutActionContainer)
---@field onEffectTick fun(target: BahamutPlayer, effect: BahamutStatusArgument)
---@field onEffectLose fun(target: BahamutPlayer, effect: BahamutStatusArgument)
---@field onCommandStart fun(effect: BahamutStatusScriptRecord, owner: BahamutActionActor, command: BahamutActionParams, actionContainer: BahamutActionContainer)
---@field onCommandFinish fun(effect: BahamutStatusScriptRecord, owner: BahamutActionActor, command: BahamutActionParams, actionContainer: BahamutActionContainer)
---@field onHit fun(effect: BahamutStatusScriptRecord, attacker: BahamutActionActor, defender: BahamutActionTarget, params: BahamutActionParams, action: BahamutActionResult, actionContainer: BahamutActionContainer)
---@field onDamageTaken fun(effect: BahamutStatusArgument, hit: BahamutDamageTakenHit, requests: BahamutDamageTakenRequests)
---@field onCrit fun(effect: BahamutStatusScriptRecord, attacker: BahamutActionActor, defender: BahamutActionTarget, params: BahamutActionParams, action: BahamutActionResult, actionContainer: BahamutActionContainer)
---@field onBlock fun(effect: BahamutStatusScriptRecord, attacker: BahamutActionActor, defender: BahamutActionTarget, params: BahamutActionParams, action: BahamutActionResult, actionContainer: BahamutActionContainer)
---@field onHealed fun(effect: BahamutStatusScriptRecord, caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionParams, action: BahamutActionResult, actionContainer: BahamutActionContainer)
