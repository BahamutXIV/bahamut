-----------------------------------
-- Sanguine Rite II
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

-- After phase: 30 percent of the final hit returns as MP with the recovery row.
-- Rite III runs ahead of Rite II when both are held.
function effectObject.onDamageTaken(effect, hit, requests)
    requests.restoreMp(math.floor(hit.amount * 0.30), true)
end

return effectObject
