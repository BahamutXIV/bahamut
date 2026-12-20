-----------------------------------
-- Mob Skill: Wicked Wheel
-- Command ID: 23538
-- Garuda spins her wings and strikes everyone within 10 yalms of her.
-----------------------------------

require('instances/quests/The_Howling_Eye/garuda')

---@type BahamutMobskillScript
local mobskillObject = {}

-- Blunt physical [CL]: 806-929 on the video's Lv50 tank [video goKSqF9fldE 0:54, 2:51].
-- The catalog potency is in percent of a weapon skill, times the version's scale.
-- The 1.x guides' knockback is not sent.
function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    action.amount = bahamut.garuda.magnitude(caster, params, 'wheel')
    action.doAction(caster, target, params, actionContainer)
end

return mobskillObject
