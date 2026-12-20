-----------------------------------
-- Mob Skill: Aerial Blast
-- Command ID: 23546
-- Garuda strikes the whole arena from among the monoliths.
-----------------------------------

require('instances/quests/The_Howling_Eye/garuda')

---@type BahamutMobskillScript
local mobskillObject = {}

-- Wind magic [CL]: about 2,000 with most monolith tiers standing [video goKSqF9fldE
-- 4:41.5]. The catalog potency is the magnitude per 1000, times the version's scale and
-- its scale for the tiers lost. A player behind a standing monolith is passed over.
function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    if bahamut.garuda.spares(caster, target) then
        return
    end

    action.amount = bahamut.garuda.magnitude(caster, params, 'aerial', bahamut.garuda.aerialScale(caster))
    action.doAction(caster, target, params, actionContainer)
end

return mobskillObject
