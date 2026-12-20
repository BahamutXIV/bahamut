-----------------------------------
-- Spell: Esuna
-- Command ID: 27357
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Sacred Prism turns this spell into an area around its target.
spellObject.areaConversion = true

function spellObject.onMagicPrepare(caster, target, params)
    return bahamut.jobUtils.whiteMage.checkEsuna(caster, target, params)
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    bahamut.jobUtils.whiteMage.castEsuna(caster, target, params, action, actionContainer)
end

return spellObject
