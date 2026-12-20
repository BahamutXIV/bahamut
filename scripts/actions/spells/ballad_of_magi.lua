-----------------------------------
-- Spell: Ballad Of Magi
-- Command ID: 27237
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onMagicStart(caster, target, params)
    bahamut.jobUtils.bard.configureBallad(caster, params)
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    bahamut.classUtils.archer.removePriorSong(caster, target,
        {
            bahamut.statusEffect.SWIFTSONG,
            bahamut.statusEffect.PAEON_OF_WAR,
            bahamut.statusEffect.MINUET_OF_RIGOR,
            bahamut.statusEffect.BALLAD_OF_MAGI,
        })
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

return spellObject
