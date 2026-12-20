-----------------------------------
-- Spell: Paeon Of War
-- Command ID: 27238
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onMagicStart(caster, target, params)
    bahamut.jobUtils.bard.configurePaeon(caster, params)
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    bahamut.classUtils.archer.removePriorSong(caster, target,
        {
            bahamut.statusEffect.SWIFTSONG,
            bahamut.statusEffect.BALLAD_OF_MAGI,
            bahamut.statusEffect.MINUET_OF_RIGOR,
        })
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

return spellObject
