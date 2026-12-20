-----------------------------------
-- Mob Skill: Mistral Song
-- Command ID: 23540
-- Garuda lets go a cone of wind 30 yalms long from where she lands.
-----------------------------------

require('instances/quests/The_Howling_Eye/garuda')

---@type BahamutMobskillScript
local mobskillObject = {}

-- Wind magic [CL]: 2,760 on an unsheltered tank under Sentinel, so about 3,000
-- [video goKSqF9fldE 2:57.5]. The catalog potency is the magnitude per 1000, times
-- the version's scale. Players behind a standing monolith, or outside the version's
-- cone, are passed over. The knockback is not sent.
function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    if bahamut.garuda.spares(caster, target) then
        return
    end

    action.amount = bahamut.garuda.magnitude(caster, params, 'song')
    action.doAction(caster, target, params, actionContainer)
end

return mobskillObject
