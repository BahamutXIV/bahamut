-----------------------------------
-- Foresight
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.PARRY, 200)
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.PARRY, 200)
end

return effectObject
