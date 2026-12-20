-----------------------------------
-- Regen
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onEffectTick(target, effect)
    local healed = target.hp + effect.magnitude
    if target.hpMax > 0 and healed > target.hpMax then
        healed = target.hpMax
    end

    target:setHP(healed)
end

function effectObject.onEffectLose(target, effect)
end

return effectObject
