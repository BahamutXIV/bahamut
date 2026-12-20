-----------------------------------
-- Ability: Antagonize
-- Command ID: 27187
-- The holder's script enmity scales x1.5, x1.65 at tier 2
-- with Fighter's Burgeonet (rule in scripts/globals/job_utils/warrior.lua).
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.jobUtils.warrior.applyAntagonizeGearBonus(caster, params)
    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.actions.selfStatus(caster, target, params, action, actionContainer)
end

return abilityObject
