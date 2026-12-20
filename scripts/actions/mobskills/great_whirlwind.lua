-----------------------------------
-- Mob Skill: Great Whirlwind
-- Command ID: 23556
-- A wind column strikes whoever stands within 7 yalms of it.
-----------------------------------

require('instances/quests/The_Howling_Eye/garuda')

---@type BahamutMobskillScript
local mobskillObject = {}

-- Wind magic [CL]: one 1.x Hard video hit of 1,176, mitigation unknown [DESIGN from
-- that sample]. The catalog potency is the magnitude per 1000, times the version's
-- scale. The knockback is not sent.
function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    action.amount = bahamut.garuda.magnitude(caster, params, 'whirlwind')
    action.doAction(caster, target, params, actionContainer)
end

return mobskillObject
