-----------------------------------
-- Rampart
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

local function defense(owner)
    return 2 * math.max(owner.getLevel(), 1) + 5
end

function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.DEFENSE, defense(owner))
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.DEFENSE, defense(owner))
end

return effectObject
