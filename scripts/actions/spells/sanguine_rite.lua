-----------------------------------
-- Spell: Sanguine Rite
-- Command ID: 27307
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Sacred Prism turns this spell into an area around its target.
spellObject.areaConversion = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    if caster.hasTrait(bahamut.trait.ENHANCED_SANGUINE_RITE) then
        params.statusId = bahamut.statusEffect.SANGUINE_RITE3
    end

    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, caster, params, actionContainer, true)
end

return spellObject
