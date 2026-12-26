---@meta
-----------------------------------
-- Spec: Battle Action Callbacks
-- Bahamut returned-table contracts for client battle-action scripts.
-----------------------------------

---@alias BahamutActionActor BahamutActor|BahamutPlayer
---@alias BahamutActionTarget BahamutActor|BahamutPlayer

---@class BahamutActionParams
---@field id integer
---@field basePotency number
---@field accuracyModifier? number
---@field aoeRange? number
---@field aoeTarget? integer
---@field aoeTargetDistance? number
---@field aoeType? integer
---@field bonusCritRate? number
---@field castTimeMs? integer
---@field critDamageBonus? number
---@field critDamageModifier? number
---@field enmityModifier? number
---@field isCombo? boolean
---@field isRanged? boolean
---@field job? integer
---@field mpCost? integer
---@field numHits? integer
---@field range? number
---@field rangeHeight? number
---@field recastTimeMs? integer
---@field statusChance? number
---@field rampageHeld? boolean
---@field statusDuration? integer
---@field statusId? integer
---@field statusMagnitude? integer
---@field statusTier? integer
---@field tpCost? integer

---@class BahamutActionAbility : BahamutActionParams

---@class BahamutActionSpell : BahamutActionParams

---@class BahamutActionResult
---@field amount? number
---@field amountMitigated? number
---@field blockRate? number
---@field critRate? number
---@field enmity? number
---@field hitNum? integer
---@field hitRate? number
---@field param? any
---@field resistRate? number
---@field worldMasterTextId? integer
---@field hasLanded fun(): boolean
---@field doAction fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionParams, container: BahamutActionContainer)
---@field tryStatus fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionParams, container: BahamutActionContainer, enabled: boolean)

---@class BahamutActionContainer
---@field addHPAbsorbAction fun(actorId: integer, effectId: integer, amount: number)
---@field addMPAction fun(actorId: integer, effectId: integer, amount: number)
---@field addMPAbsorbAction fun(actorId: integer, effectId: integer, amount: number)

---@alias BahamutTargetPolicy
---| "self"
---| "friendly"
---| "friendly_ko"
---| "hostile"

-- Top-level metadata literals read by the action codegen (combat-commands.md).
---@class BahamutActionLeafMetadata
---@field targetPolicy? BahamutTargetPolicy
---@field areaConversion? boolean
---@field recastFollowsWeaponDelay? boolean
---@field ownClassScaledMp? boolean
---@field enmityCutMax? integer
---@field partyEnmity? boolean
---@field comboHalvesCast? boolean
---@field manualShot? boolean
---@field throwingWeapon? boolean
---@field selfEnmityCut? integer
---@field activationEnmity? integer
---@field aoeOverride? table

---@class BahamutAbilityScript : BahamutActionLeafMetadata
---@field onBattleCommand? fun(source: BahamutActionActor, target: BahamutActionTarget, command: BahamutBattleCommand)
---@field onAbilityPrepare? fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionAbility): integer
---@field onAbilityStart? fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionAbility): integer
---@field onUseAbility fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionAbility, action: BahamutActionResult, actionContainer: BahamutActionContainer)

---@class BahamutGatheringScript : BahamutAbilityScript
---@field onGatheringAction fun(source: BahamutActionActor, target: BahamutActionTarget, command: BahamutBattleCommand)

---@class BahamutSpellScript : BahamutActionLeafMetadata
---@field hostileMobAtFoe? boolean
---@field hostileMobOnly? boolean
---@field onBattleCommand? fun(source: BahamutActionActor, target: BahamutActionTarget, command: BahamutBattleCommand)
---@field onMagicPrepare? fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionSpell): integer
---@field onMagicStart? fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionSpell): integer
---@field onSpellCast fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionSpell, action: BahamutActionResult, actionContainer: BahamutActionContainer)
---@field onCombo? fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionParams)

---@class BahamutWeaponskillScript : BahamutActionLeafMetadata
---@field onBattleCommand? fun(source: BahamutActionActor, target: BahamutActionTarget, command: BahamutBattleCommand)
---@field onWeaponSkillPrepare? fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionParams): integer
---@field onWeaponSkillStart? fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionParams): integer
---@field onUseWeaponSkill fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionParams, action: BahamutActionResult, actionContainer: BahamutActionContainer)
---@field onCombo? fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionParams)
---@field onPositional? fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionParams)

---@class BahamutMobskillScript : BahamutActionLeafMetadata
---@field aoeRelation? "hostile"|"all_combatants"
---@field onMobBattleCommand? fun(source: BahamutMobBattleCommand, target: BahamutActionTarget, command: BahamutBattleCommand)
---@field onMobWeaponSkill fun(caster: BahamutActionActor, target: BahamutActionTarget, params: BahamutActionParams, action: BahamutActionResult, actionContainer: BahamutActionContainer)
