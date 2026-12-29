-----------------------------------
-- Mob Skill: Impish Incantations
-- Command ID: 23116
-----------------------------------

---@type BahamutMobskillScript
local mobskillObject = {}

-- "uses [command] on [target], but fails":
-- xivl-client-data:manifests/tables.json worldMaster.csv row 30208.
local failsTextId = 30208
-- The client's effect id for a result with no reaction.
local noReactionEffect = 0x60000000

-- Brother from Another Mother's imps fail the incantation, as on video (inferred id).
local function fails(caster)
    local spawns = bahamut.battleNpcSpawn.EASTERN_THANALAN
    return caster.battleNpcId == spawns.RUNAGATE_IMP_1 or
        caster.battleNpcId == spawns.RUNAGATE_IMP_2 or
        caster.battleNpcId == spawns.RUNAGATE_IMP_3
end

function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    if fails(caster) then
        caster:pushActionResult(target.actorId, 0, 0, false, noReactionEffect, failsTextId, action.param, 1, 1, 0)
        return
    end

    action.amount = params.basePotency
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

return mobskillObject
