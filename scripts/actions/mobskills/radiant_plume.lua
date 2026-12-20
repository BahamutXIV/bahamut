-----------------------------------
-- Mob Skill: Radiant Plume
-- Command ID: 23376
-- A column of fire 7.5 yalms across where an Ifrit marker stands.
-----------------------------------

require('instances/quests/The_Bowl_of_Embers/ifrit')

---@type BahamutMobskillScript
local mobskillObject = {}

-- Fire magic: the catalog potency is the move's magnitude per 1000, fitted to the
-- retail Hard fight (ifrit_fight.xiv), times the running version's scale.
function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    action.amount = bahamut.ifrit.magnitude(caster, params)
    action.doAction(caster, target, params, actionContainer)
end

return mobskillObject
