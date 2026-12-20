-----------------------------------
-- Medicated
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onEffectTick(target, effect)
end

function effectObject.onEffectLose(target, effect)
    local consumables = bahamut ~= nil and bahamut.consumables or nil
    if consumables == nil or consumables.clear == nil then
        return
    end

    consumables.clear(target, 'medicated')
end

return effectObject
