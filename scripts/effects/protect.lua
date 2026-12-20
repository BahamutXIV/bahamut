-----------------------------------
-- Protect
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    local defenseBuff = math.floor(effect.getMagnitude() / 4.5)

    owner.addMod(bahamut.modifier.DEFENSE, defenseBuff)
end

function effectObject.onLose(owner, effect, actionContainer)
    local defenseBuff = math.floor(effect.getMagnitude() / 4.5)

    owner.subtractMod(bahamut.modifier.DEFENSE, defenseBuff)
end

return effectObject
