-----------------------------------
-- Sleep
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

-- After phase: any positive final damage wakes the holder.
function effectObject.onDamageTaken(effect, hit, requests)
    requests.removeHolder()
end

return effectObject
