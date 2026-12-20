-----------------------------------
-- Spell: Absorb DEF
-- Command ID: 28648
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onMagicPrepare(caster, target, params)
    return target ~= nil and 0 or -1
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    action.doActionNoDamage(caster, target, params, actionContainer)
    if action.hasLanded() then
        bahamut.actions.applyAbsorbPair(caster, target, bahamut.statusEffect.DEF_ABSORBED, bahamut.statusEffect.ABSORB_DEF, 20, 30)
    end
end

return spellObject
