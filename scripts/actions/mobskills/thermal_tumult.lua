-----------------------------------
-- Mob Skill: Thermal Tumult
-- Command ID: 23552
-- The Satin Plume puts everyone within 5 yalms of it to sleep.
-----------------------------------

---@type BahamutMobskillScript
local mobskillObject = {}

-- No damage attribute or element [CL]. The catalog sleep lasts 30 s, after a 1.x
-- guide's "sleep lasts 30 seconds" [DESIGN].
function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.noDamageStatus(caster, target, params, action, actionContainer)
end

return mobskillObject
