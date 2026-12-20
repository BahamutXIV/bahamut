-----------------------------------
-- Spell: Curaga
-- Command ID: 27348
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onSpellCast(caster, target, params, action, actionContainer, cast)
    bahamut.jobUtils.whiteMage.useCuraga(caster, target, params, action, actionContainer, cast)
end

function spellObject.onBattleCommand(source, target, command)
    return bahamut.actions.run(spellObject, source, target, command,
        bahamut.jobUtils.whiteMage.buildCuragaCast(source, command))
end

return spellObject
