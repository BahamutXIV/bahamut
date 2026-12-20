-----------------------------------
-- Spell: Absorb EVA
-- Command ID: 28654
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
        bahamut.actions.applyAbsorbPair(caster, target, bahamut.statusEffect.EVA_ABSORBED, bahamut.statusEffect.ABSORB_EVA, 20, 30)
    end
end

return spellObject
