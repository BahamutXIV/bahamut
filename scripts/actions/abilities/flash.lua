-----------------------------------
-- Ability: Flash
-- Command ID: 27145
-- 380 flat enmity, like Provoke. A 1.21a
-- report found no difference between Provoke and Flash enmity.
-- xivl-captures:studies/bluegartr-stat-tests/derived/enmity.csv
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

-- Enhanced Flash II widens Flash to a target-centered circle.
abilityObject.aoeOverride =
{
    trait = bahamut.trait.ENHANCED_FLASH_II,
    shape = bahamut.aoeType.CIRCLE,
    origin = bahamut.aoeOrigin.TARGET,
}

function abilityObject.onAbilityStart(caster, target, params)
    bahamut.classUtils.gladiator.applyFlashBlind(caster, params)

    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.classUtils.gladiator.useFlash(caster, target, params, action, actionContainer)
end

return abilityObject
