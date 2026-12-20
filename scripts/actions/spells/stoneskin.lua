-----------------------------------
-- Spell: Stoneskin
-- Command ID: 27350
-- xivl-captures:studies/se-forum-white-mage-41900/derived/enhancing-magic.csv
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Sacred Prism turns this spell into an area around its target.
spellObject.areaConversion = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    bahamut.jobUtils.whiteMage.useStoneskin(caster, target, params, action, actionContainer)
end

return spellObject
