-----------------------------------
-- Spinning Heel
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

-- The kick is one auto-attack hit beyond the weapon's own swing.
function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.HIT_COUNT, 1)
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.HIT_COUNT, 1)
end

return effectObject
