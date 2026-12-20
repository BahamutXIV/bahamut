-----------------------------------
-- Ability: Mighty Strikes
-- Command ID: 27189
-- While held, the Marauder-line holder's physical script attacks
-- always crit without a crit roll (rule in scripts/globals/job_utils/warrior.lua).
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.actions.selfStatus(caster, target, params, action, actionContainer)
end

return abilityObject
