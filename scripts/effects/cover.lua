-----------------------------------
-- Cover
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

-- After phase: tier 2 returns a quarter of the final hit as MP, without a row.
function effectObject.onDamageTaken(effect, hit, requests)
    if effect.tier == 2 then
        requests.restoreMp(math.floor(hit.amount * 0.25), false)
    end
end

return effectObject
