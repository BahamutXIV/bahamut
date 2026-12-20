-----------------------------------
-- Mob Skill: Slipstream
-- Command ID: 23539
-- Wind in a 90-degree cone 10 yalms long; it stuns those it hits.
-----------------------------------

require('instances/quests/The_Howling_Eye/garuda')

---@type BahamutMobskillScript
local mobskillObject = {}

-- Wind magic [CL]: about 750, 477-1024 on the video's tank [video goKSqF9fldE].
-- The catalog potency is the magnitude per 1000, times the version's scale. The
-- catalog stun lasts 3 s: the video reads 4-8 s from log lines, and 5 s played too long [DESIGN].
function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    action.amount = bahamut.garuda.magnitude(caster, params, 'slipstream')
    action.doAction(caster, target, params, actionContainer)
    if action.hasLanded() then
        action.tryStatus(caster, target, params, actionContainer, true)
    end
end

return mobskillObject
