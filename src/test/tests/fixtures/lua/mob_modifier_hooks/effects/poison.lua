local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    error('forced failure')
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(128, 1)
end

return effectObject
