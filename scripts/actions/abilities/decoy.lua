-----------------------------------
-- Ability: Decoy
-- Command ID: 27222
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

-- MP follows the spell cost curve of the caster's own class level, and the command needs that class as the main one.
abilityObject.ownClassScaledMp = true

function abilityObject.onAbilityStart(caster, target, params)
    -- Enhanced Decoy: Renders Decoy capable of evading melee attacks.
    if caster.hasTrait(bahamut.trait.ENHANCED_DECOY) then
        params.statusId = bahamut.statusEffect.DECOY2
    end

    return 0
end

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.actions.selfStatus(caster, target, params, action, actionContainer)
end

return abilityObject
