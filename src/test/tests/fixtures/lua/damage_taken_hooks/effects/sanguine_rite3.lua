local effectObject = {}

function effectObject.onDamageTaken(effect, hit, requests)
    requests.restoreMp(5, 1)
end

return effectObject
