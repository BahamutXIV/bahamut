-----------------------------------
-- Mob Skill: Eye of the Storm
-- Command ID: 23559
-- The west wind strikes everyone between its eye and the arena edge.
-----------------------------------

require('instances/quests/The_Howling_Eye/garuda')

---@type BahamutMobskillScript
local mobskillObject = {}

-- Wind magic [CL]: about 1,700 on contact [web]. The catalog potency is the magnitude
-- per 1000, times the version's scale; the final west wind hits harder. Players in the
-- eye are passed over. It only hits: Garuda's storm draws nobody in.
function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    if bahamut.garuda.spares(caster, target) then
        return
    end

    action.amount = bahamut.garuda.magnitude(caster, params, 'eye', bahamut.garuda.eyeScale(caster))
    action.doAction(caster, target, params, actionContainer)
end

return mobskillObject
