-----------------------------------
-- Weaponskill: Skull Sunder
-- Command ID: 27191
-- A 1.21a report gives a 1.75x combo bonus atop damage enmity.
-- xivl-captures:studies/bluegartr-stat-tests/derived/enmity.csv
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onCombo(caster, target, params)
    params.enmityModifier = 2.75
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return weaponskillObject
