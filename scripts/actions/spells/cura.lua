-----------------------------------
-- Spell: Cura
-- Command ID: 27347
-- Heals the Cure model at magnitude 2000, twice Cure.
-- xivl-captures:studies/bluegartr-stat-tests/derived/cure-potency.csv
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Sacred Prism turns this spell into an area around its target.
spellObject.areaConversion = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    action.amount = bahamut.combat.magicDamage.healAmount(caster, target, params.basePotency)

    action.doAction(caster, target, params, actionContainer)
end

return spellObject
