-----------------------------------
-- Hallowed Ground
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.DAMAGE_TAKEN_DOWN, 100)
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.DAMAGE_TAKEN_DOWN, 100)
end

return effectObject
