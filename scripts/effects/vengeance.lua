-----------------------------------
-- Vengeance
-- onDamageTaken(effect, hit, requests) runs in the before phase: when the
-- runtime says the attacker can be countered (hit.retaliates), it halves the
-- hit and requests a counter of the halved amount plus one, so an absorbed hit
-- still counters. The runtime ships the counter row.
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onDamageTaken(effect, hit, requests)
    if not hit.retaliates or (not hit.physical and effect.tier ~= 2) then
        return
    end

    local halved = math.max(math.floor(hit.amount / 2), 1)
    requests.setAmount(halved)
    requests.requestCounter(halved + 1)
end

return effectObject
