-----------------------------------
-- Sentinel
-- onDamageTaken(effect, hit, requests) runs in the before phase and cuts the
-- hit by 30 percent, or 50 at tier 2, as its own factor ahead of the generic
-- damage-taken percentages.
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onDamageTaken(effect, hit, requests)
    local pct = effect.tier == 2 and 50 or 30
    requests.setAmount(math.floor(hit.amount * (100 - pct) / 100))
end

return effectObject
