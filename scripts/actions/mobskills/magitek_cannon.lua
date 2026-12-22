-----------------------------------
-- Mob Skill: Magitek Cannon
-- Command ID: 23224
-----------------------------------

---@type BahamutMobskillScript
local mobskillObject = {}

-- The blast strikes every combatant in its circle, the imperials beside the player included (D57ud5qfi4w 03:12-03:16, x8IacxNOFKI 09:34).
mobskillObject.aoeRelation = 'all_combatants'

-- From the recordings: a blast hits players for 8629-9999 and imperials for
-- 8921-9823 and never misses anyone inside its circle (D57ud5qfi4w 03:12-03:16, 6Ofxzx8leF4 3:52).
local blastMinimum = 8629
local blastMaximum = 9999

function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    caster:pushActionResult(target.actorId, math.random(blastMinimum, blastMaximum), 0)
end

return mobskillObject
