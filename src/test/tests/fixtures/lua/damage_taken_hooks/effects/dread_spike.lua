local effectObject = {}

function effectObject.onDamageTaken(effect, hit, requests)
    requests.setAmount(1)
    requests.setAmount(2)
end

return effectObject
