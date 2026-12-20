-----------------------------------
-- Magic Evasion Down
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.MAGIC_EVASION, effect.getMagnitude())
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.MAGIC_EVASION, effect.getMagnitude())
end

return effectObject
