-----------------------------------
-- Power Surge III
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    bahamut.classUtils.lancer.gainPowerSurge(owner, effect)
end

function effectObject.onLose(owner, effect, actionContainer)
    bahamut.classUtils.lancer.losePowerSurge(owner, effect)
end

return effectObject
