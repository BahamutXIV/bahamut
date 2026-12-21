-----------------------------------
-- Dread Spike
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

-- Before phase: a physical hit heals half of it (all at tier 2), nullifies the
-- hit, and consumes the status even when the share is 0.
function effectObject.onDamageTaken(effect, hit, requests)
    if hit.amount <= 0 or not hit.physical then
        return
    end

    local absorbPercent = 0.5
    if effect.tier == 2 then
        absorbPercent = 1
    end

    local absorbed = math.floor(hit.amount * absorbPercent)
    if absorbed > 0 then
        requests.healHp(absorbed)
    end

    requests.removeHolder()
    requests.setAmount(0)
end

return effectObject
