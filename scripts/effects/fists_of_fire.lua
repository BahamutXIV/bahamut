-----------------------------------
-- Fists of Fire
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onEffectTick(owner, effect)
    bahamut.jobUtils.monk.payFistsUpkeep(owner, effect)
end

return effectObject
