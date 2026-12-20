-----------------------------------
-- Outmaneuver II
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.RAW_BLOCK_RATE, 30)
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.RAW_BLOCK_RATE, 30)
end

return effectObject
