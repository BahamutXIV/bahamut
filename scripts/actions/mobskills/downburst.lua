-----------------------------------
-- Mob Skill: Downburst
-- Command ID: 23537
-- Garuda or a mirage strikes a 90-degree cone 10 yalms long before it.
-----------------------------------

require('instances/quests/The_Howling_Eye/garuda')

---@type BahamutMobskillScript
local mobskillObject = {}

-- Blunt physical [CL]: about 850 unblocked from Garuda, 907-961 from the mirages
-- [video goKSqF9fldE]. The catalog potency is in percent of a weapon skill, times
-- the version's scale; the mirages hit harder through their pool's damage multiplier.
function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    action.amount = bahamut.garuda.magnitude(caster, params, 'downburst')
    action.doAction(caster, target, params, actionContainer)
end

return mobskillObject
