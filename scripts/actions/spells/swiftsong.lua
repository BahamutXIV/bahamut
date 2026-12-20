-----------------------------------
-- Spell: Swiftsong
-- Command ID: 27226
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    bahamut.classUtils.archer.removePriorSong(caster, target,
        {
            bahamut.statusEffect.PAEON_OF_WAR,
            bahamut.statusEffect.BALLAD_OF_MAGI,
            bahamut.statusEffect.MINUET_OF_RIGOR,
        })
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

return spellObject
