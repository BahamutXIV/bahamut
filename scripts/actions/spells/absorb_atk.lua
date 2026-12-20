-----------------------------------
-- Spell: Absorb ATK
-- Command ID: 28645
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
    if action.hasLanded() then
        bahamut.actions.applyAbsorbPair(caster, target, bahamut.statusEffect.ATK_ABSORBED, bahamut.statusEffect.ABSORB_ATK, 20, 30)
    end
end

return spellObject
