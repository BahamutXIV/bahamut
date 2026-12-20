-----------------------------------
-- Spell: Regen
-- Command ID: 27358
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Regen heals friends; Sacred Prism turns it into an area around its target.
spellObject.targetPolicy = "friendly"
spellObject.areaConversion = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    bahamut.jobUtils.whiteMage.applyRegen(caster, params)
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

return spellObject
