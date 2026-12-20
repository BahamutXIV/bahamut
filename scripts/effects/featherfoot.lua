-----------------------------------
-- Featherfoot
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.RAW_EVADE_RATE, 15)
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.RAW_EVADE_RATE, 15)
end

return effectObject
