-----------------------------------
-- Divine Veil
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.RAW_BLOCK_RATE, 100)
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.RAW_BLOCK_RATE, 100)
end

return effectObject
