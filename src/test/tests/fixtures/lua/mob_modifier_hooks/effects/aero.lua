local effectObject = {}

-- An owner call with no mob meaning fails the hook.
function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(128, 1)
    owner.delHP(10, actionContainer)
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(128, 1)
end

return effectObject
