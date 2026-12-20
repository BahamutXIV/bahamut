-----------------------------------
-- Spell: Siphon TP
-- Command ID: 28663
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Only a hostile mob takes this leaf, at its foe. A player keeps the generic path.
spellObject.hostileMobOnly = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    action.doActionNoDamage(caster, target, params, actionContainer)
    if not action.hasLanded() then
        return
    end

    local drained = math.min(math.max(0, target.tp), math.max(0, 3000 - caster.tp), params.basePotency)
    if drained > 0 then
        target:setTP(target.tp - drained)
        actionContainer.addTPAbsorbAction(caster.actorId, bahamut.gameMessage.MP_RECOVERED, drained)
    end
end

return spellObject
