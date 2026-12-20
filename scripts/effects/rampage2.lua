-----------------------------------
-- Rampage II
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onEffectTick(owner, effect)
    if owner.statusEffects.hasStatusEffect(bahamut.statusEffect.ENDURING_MARCH) then
        return
    end

    effect.setExtra(math.max(effect.getExtra() - 1, 0))
end

return effectObject
