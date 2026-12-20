local effectObject = {}

-- No loss hook: a loss is absent.
function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(128, 15)
end

return effectObject
