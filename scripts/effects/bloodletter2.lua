-----------------------------------
-- Bloodletter II
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.REGEN_DOWN, 15)
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.REGEN_DOWN, 15)
end

return effectObject
