-----------------------------------
-- Mob Skill: Featherlance
-- Command ID: 23550
-- A Razor Plume bursts, striking everyone within 8 yalms of it.
-----------------------------------

require('instances/quests/The_Howling_Eye/garuda')

---@type BahamutMobskillScript
local mobskillObject = {}

-- Wind magic [CL]: about 1,000 per burst [web]. The catalog potency is the magnitude
-- per 1000, times the version's scale.
function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    action.amount = bahamut.garuda.magnitude(caster, params, 'featherlance')
    action.doAction(caster, target, params, actionContainer)
end

return mobskillObject
