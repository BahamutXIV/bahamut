-----------------------------------
-- Mob Skill: Rage of the Deep
-- Command ID: 23061
-- The monster gives itself Berserk and deals no damage. The duration is
-- xivl-client-data:derived/status_names.csv row 223160 column 47, read as
-- seconds. The status raises the monster's Attack natively.
-----------------------------------

---@type BahamutMobskillScript
local mobskillObject = {}

mobskillObject.targetPolicy = 'self'

function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    -- With no amount, the result row is the status tryStatus lands.
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

return mobskillObject
