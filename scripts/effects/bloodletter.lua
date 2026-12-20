-----------------------------------
-- Bloodletter
-----------------------------------

local effectObject = {}

-- A mob holder carries only the modifier; the end-of-bleed hit is dealt where
-- the mob's statuses expire.
function effectObject.onMobGain(owner, effect, actionContainer)
    owner.addMod(bahamut.modifier.REGEN_DOWN, 15)
end

function effectObject.onMobLose(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.REGEN_DOWN, 15)
end

return effectObject
