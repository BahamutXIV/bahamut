-----------------------------------
-- Ability: Elusive Jump
-- Command ID: 27267
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

-- Only described as an enmity-down back-jump with no measured amount, so the
-- cut equals Chameleon's [DESIGN].
-- xivl-captures:studies/elemen-battle-actions/derived/battle-actions.csv:100
abilityObject.selfEnmityCut = 840

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    action.doAction(caster, target, params, actionContainer)
end

return abilityObject
