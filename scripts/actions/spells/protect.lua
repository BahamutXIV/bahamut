-----------------------------------
-- Spell: Protect
-- Command ID: 27351
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    params.statusMagnitude = caster.getMod(bahamut.modifier.ENHANCEMENT_MAGIC_POTENCY)

    -- Enhanced Protect selects the stronger defense status.
    bahamut.classUtils.conjurer.applyTraitStatusId(
        caster, params, bahamut.trait.ENHANCED_PROTECT, bahamut.statusEffect.PROTECT2)

    -- Protect and Protect II are one family: the incoming status replaces the other.
    local otherId = bahamut.statusEffect.PROTECT2
    if params.statusId == otherId then
        otherId = bahamut.statusEffect.PROTECT
    end

    -- getStatusEffect reads only the caster's container; getEffects reads the target's.
    local effects = target.statusEffects
    if effects ~= nil and effects.getEffects ~= nil then
        for _, held in ipairs(effects.getEffects()) do
            if held.id == otherId then
                effects.removeStatusEffect(otherId)
                break
            end
        end
    end

    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

return spellObject
