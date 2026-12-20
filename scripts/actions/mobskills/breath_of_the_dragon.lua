-----------------------------------
-- Mob Skill: Breath Of The Dragon
-- Command ID: 23458
-----------------------------------

---@type BahamutMobskillScript
local mobskillObject = {}

function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return mobskillObject
