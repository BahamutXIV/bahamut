-----------------------------------
-- Hundred Fists
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.DELAY, effect.getMagnitude())
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.DELAY, effect.getMagnitude())
end

return effectObject
