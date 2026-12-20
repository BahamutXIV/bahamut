-----------------------------------
-- Spell: Minuet Of Rigor
-- Command ID: 27239
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onMagicStart(caster, target, params)
    bahamut.jobUtils.bard.configureMinuet(caster, params)
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    bahamut.classUtils.archer.removePriorSong(caster, target,
        {
            bahamut.statusEffect.SWIFTSONG,
            bahamut.statusEffect.BALLAD_OF_MAGI,
            bahamut.statusEffect.PAEON_OF_WAR,
        })
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

return spellObject
