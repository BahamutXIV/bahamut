-----------------------------------
-- Tempered Will
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.KNOCKBACK_IMMUNE, 1)
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.KNOCKBACK_IMMUNE, 1)
end

return effectObject
