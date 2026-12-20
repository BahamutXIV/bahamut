-----------------------------------
-- Mob Skill: Hellfire
-- Command ID: 23409
-- Ifrit burns the whole arena once his infernal nails are gone.
-----------------------------------

require('instances/quests/The_Bowl_of_Embers/ifrit')

---@type BahamutMobskillScript
local mobskillObject = {}

-- Fire magic: the catalog potency is the move's magnitude per 1000, fitted to the
-- retail Hard fight (ifrit_fight.xiv), times the running version's scale. Each
-- nail still standing when it comes makes it hit harder.
function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    local nails = bahamut.ifrit.hellfireScale(caster)
    action.amount = bahamut.ifrit.magnitude(caster, params, nails)
    action.doAction(caster, target, params, actionContainer)
end

return mobskillObject
