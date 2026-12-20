-----------------------------------
-- Spell: Absorb ACC
-- Command ID: 28651
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- The row's main target names the caster. A hostile mob casts it at its foe.
spellObject.hostileMobAtFoe = true

function spellObject.onMagicPrepare(caster, target, params)
    return target ~= nil and 0 or -1
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    action.doActionNoDamage(caster, target, params, actionContainer)
    if action.tryStatus(caster, target, params, actionContainer, true) then
        bahamut.actions.applyAbsorbPair(caster, target, bahamut.statusEffect.ACC_ABSORBED, bahamut.statusEffect.ABSORB_ACC, 20, 30)
    end
end

return spellObject
