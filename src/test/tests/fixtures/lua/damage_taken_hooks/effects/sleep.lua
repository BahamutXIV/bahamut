local effectObject = {}

function effectObject.onDamageTaken(effect, hit, requests)
    requests.setAmount(hit.amount + 7)
    requests.restoreMp(3, true)
    requests.removeHolder()
end

return effectObject
