-----------------------------------
-- Blissful Mind
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onEffectTick(owner, effect)
    local percentPerSecond = 0.0030

    if effect.getTier() == 2 then
        percentPerSecond = 0.005
    end

    -- The store is a whole number, so a tick adds the whole MP its fractional share crosses.
    -- Small pools still accumulate, because the remainder carries in the tick count.
    local share = percentPerSecond * owner.mpMax + 0.25
    local ticks = effect.tickCount
    local stored = effect.getExtra() + math.floor(ticks * share) - math.floor((ticks - 1) * share)
    if stored >= effect.getMagnitude() then
        owner.statusEffects.replaceEffect(effect, bahamut.statusEffect.FULLY_BLISSFUL_MIND, 1, effect.getMagnitude(), 0xffffffff)
    else
        effect.setExtra(stored)
    end
end

return effectObject
