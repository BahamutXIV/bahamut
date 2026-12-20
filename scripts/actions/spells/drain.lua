-----------------------------------
-- Spell: Drain
-- Command ID: 28610
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onMagicPrepare(caster, target, params)
    return target ~= nil and 0 or -1
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    action.amount = params.basePotency
    action.doAction(caster, target, params, actionContainer)
    if action.hasLanded() and action.amount > 0 then
        local missingHp = math.max(0, caster.hpMax - caster.hp)
        local recovered = math.min(action.amount, missingHp)
        if recovered > 0 then
            actionContainer.addHPAbsorbAction(caster.actorId, 30332, recovered)
        end
    end
end

return spellObject
