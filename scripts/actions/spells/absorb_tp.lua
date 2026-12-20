-----------------------------------
-- Spell: Absorb TP
-- Command ID: 28657
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onMagicPrepare(caster, target, params)
    return target ~= nil and 0 or -1
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    action.doActionNoDamage(caster, target, params, actionContainer)
    if not action.tryStatus(caster, target, params, actionContainer, true) then
        return
    end

    local available = math.max(0, target.tp)
    local room = math.max(0, 3000 - caster.tp)
    local drained = math.min(available, room, params.basePotency)
    if drained > 0 then
        target:setTP(target.tp - drained)
        actionContainer.addTPAbsorbAction(caster.actorId, bahamut.gameMessage.MP_RECOVERED, drained)
    end
end

return spellObject
