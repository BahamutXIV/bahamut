-----------------------------------
-- Taunted
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

-- A mob holder only attacks the taunter while the status lasts.
function effectObject.onGain(owner, effect, actionContainer)
    owner.lockEnmity(effect.getSource())
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.clearEnmityLock()
end

return effectObject
