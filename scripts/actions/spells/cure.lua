-----------------------------------
-- Spell: Cure
-- Command ID: 27346
-- xivl-captures:studies/bluegartr-stat-tests/derived/cure-potency.csv
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Cure heals friends; Sacred Prism turns it into an area around its target.
spellObject.targetPolicy = "friendly"
spellObject.areaConversion = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    action.amount = bahamut.combat.magicDamage.healAmount(caster, target, params.basePotency)

    action.doAction(caster, target, params, actionContainer)
end

return spellObject
