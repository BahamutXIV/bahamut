-----------------------------------
-- Spell: Holy Succor
-- Command ID: 27149
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    action.amount = bahamut.combat.magicDamage.healAmount(caster, target, params.basePotency)

    bahamut.jobUtils.paladin.applyHolySuccorGearBonus(caster, action)

    action.doAction(caster, target, params, actionContainer)

    bahamut.jobUtils.paladin.applyHolySuccorAbsorb(caster, target, action, actionContainer)
end

return spellObject
