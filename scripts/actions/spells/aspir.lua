-----------------------------------
-- Spell: Aspir
-- Command ID: 28614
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

    local available = math.max(0, target.mp)
    local room = math.max(0, caster.mpMax - caster.mp)
    local drained = math.min(available, room, params.basePotency)
    if drained > 0 then
        target:setMP(target.mp - drained)
        actionContainer.addMPAbsorbAction(caster.actorId, bahamut.gameMessage.MP_RECOVERED, drained)
    end
end

return spellObject
