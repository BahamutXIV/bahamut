-----------------------------------
-- Ability: Second Wind
-- Command ID: 27100
-- xivl-captures:studies/se-forum-second-wind-51208/derived/second-wind-claims.csv
-- http://forum.square-enix.com/ffxiv/threads/51208-2nd-wind-modifier
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

-- Second Wind heals the caster.
abilityObject.targetPolicy = "self"

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.classUtils.pugilist.useSecondWind(caster, target, params, action, actionContainer)
end

return abilityObject
