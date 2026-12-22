local effectObject = {}

-- hit.amount selects the one request the hook makes, so a refusal is never
-- masked by a second request of the same kind.
local cases =
{
    [1] = function(requests) requests.healHp(1.5) end,
    [2] = function(requests) requests.healHp(-1) end,
    [3] = function(requests) requests.healHp(0 / 0) end,
    [4] = function(requests) requests.setShieldPool(1 / 0) end,
    [5] = function(requests) requests.noSuchRequest(1) end,
    [6] = function(requests) requests.setAmount() end,
    [7] = function(requests) requests.setAmount(4294967296) end,
    [8] = function(requests) requests.restoreMp(2147483648, false) end,
    [9] = function(requests) requests.setShieldPool(2147483648) end,
    [10] = function(requests) requests.requestCounter(0) end,
    [11] = function(requests) requests.restoreMp(4294967295, true) end,
    [12] = function(requests) requests.restoreMp(2147483647, false) end,
    [13] = function(requests) requests.setAmount(4294967295) end,
    [14] = function(requests) requests.healHp(4294967295) end,
    [15] = function(requests) requests.setShieldPool(2147483647) end,
}

function effectObject.onDamageTaken(effect, hit, requests)
    cases[hit.amount](requests)
end

return effectObject
