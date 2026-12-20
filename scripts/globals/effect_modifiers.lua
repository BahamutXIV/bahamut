-----------------------------------
-- Effect Modifiers
-----------------------------------

bahamut = bahamut or {}
bahamut.effectModifiers = bahamut.effectModifiers or {}

local MAX_MODIFIER = 2147483647

-- Hooks for an effect whose magnitude, times scale (default 1), is added to
-- each listed modifier while it lasts. A true clamp caps the magnitude at the
-- largest 32-bit modifier value instead of failing on a larger one.
function bahamut.effectModifiers.magnitudeHooks(modifierIds, scale, clamp)
    local factor = scale or 1
    local hooks = {}

    local function amount(effect)
        local magnitude = effect.getMagnitude()
        if clamp then
            magnitude = math.min(magnitude, MAX_MODIFIER)
        end

        return factor * magnitude
    end

    function hooks.onGain(owner, effect, actionContainer)
        for _, modifierId in ipairs(modifierIds) do
            owner.addMod(modifierId, amount(effect))
        end
    end

    function hooks.onLose(owner, effect, actionContainer)
        for _, modifierId in ipairs(modifierIds) do
            owner.subtractMod(modifierId, amount(effect))
        end
    end

    return hooks
end

return bahamut.effectModifiers
