local effectObject = {}

-- The second call is refused, so the first is never performed.
function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(17, 4)
    owner.addMod(128, 1.5)
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(128, 1)
end

return effectObject
