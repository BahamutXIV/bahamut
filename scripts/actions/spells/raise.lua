-----------------------------------
-- Spell: Raise
-- Command ID: 27349
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Raise targets a KO player.
spellObject.targetPolicy = "friendly_ko"

function spellObject.onMagicStart(caster, target, params)
    -- Enhanced Raise inflicts no weakness.
    bahamut.classUtils.conjurer.applyTraitStatusId(
        caster, params, bahamut.trait.ENHANCED_RAISE, 0)
    return 0
end

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    action.doAction(caster, target, params, actionContainer)
    -- The KO target decides whether to accept; Enhanced Raise skips the Weakness aftermath.
    target:offerRaise(caster.hasTrait(bahamut.trait.ENHANCED_RAISE))
end

return spellObject
