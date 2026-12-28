-----------------------------------
-- Mob Skill: Shockbreath
-- Command ID: 23063
-----------------------------------

---@type BahamutMobskillScript
local mobskillObject = {}

-- Hearing Voices' gnats inflict nothing: ten hits on video show no Paralysis.
local function inflictsNothing(caster)
    local spawns = bahamut.battleNpcSpawn.WESTERN_THANALAN
    return caster.battleNpcId == spawns.GUANO_GNAT_1 or
        caster.battleNpcId == spawns.GUANO_GNAT_2 or
        caster.battleNpcId == spawns.GUANO_GNAT_3
end

function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    action.amount = params.basePotency
    action.doAction(caster, target, params, actionContainer)
    if not inflictsNothing(caster) then
        action.tryStatus(caster, target, params, actionContainer, true)
    end
end

return mobskillObject
