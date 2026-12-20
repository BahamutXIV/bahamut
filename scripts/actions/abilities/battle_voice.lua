-----------------------------------
-- Ability: Battle Voice
-- Command ID: 27227
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.bard.useBattleVoice(caster, target, actionContainer)
end

return abilityObject
