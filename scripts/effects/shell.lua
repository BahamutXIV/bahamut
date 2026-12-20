-----------------------------------
-- Shell
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.MAGIC_RESISTANCE, effect.getMagnitude())
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.MAGIC_RESISTANCE, effect.getMagnitude())
end

return effectObject
