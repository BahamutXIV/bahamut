-----------------------------------
-- TP Bleed
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.REGAIN, effect.getMagnitude())
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.REGAIN, effect.getMagnitude())
end

return effectObject
