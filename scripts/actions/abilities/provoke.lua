-----------------------------------
-- Ability: Provoke
-- Command ID: 27180
-- 550 flat enmity. Era reports conflict:
-- about 1000 at 1.21 and about 750 in a 1.22b guide.
-- xivl-captures:studies/bluegartr-stat-tests/derived/enmity.csv
-- xivl-captures:studies/se-forum-paladin-enmity/derived/paladin-enmity.csv
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.marauder.applyProvokeTrait(caster, params)

    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.classUtils.marauder.useProvoke(caster, target, params, action, actionContainer)
end

return abilityObject
