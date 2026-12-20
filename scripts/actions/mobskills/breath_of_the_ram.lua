-----------------------------------
-- Mob Skill: Breath Of The Ram
-- Command ID: 23460
-----------------------------------

---@type BahamutMobskillScript
local mobskillObject = {}

function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end

return mobskillObject
