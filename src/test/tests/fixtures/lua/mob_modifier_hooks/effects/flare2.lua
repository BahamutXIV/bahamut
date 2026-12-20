local effectObject = {}

-- Reads the modifier map as it was when the hook started.
function effectObject.onGain(owner, effect, actionContainer)
    owner.addMod(129, 40 - owner.getMod(129))
    owner.addMod(17, effect.getMagnitude())
    owner.subtractMod(18, effect.getTier())
    owner.lockEnmity(effect.getSource())
end

function effectObject.onLose(owner, effect, actionContainer)
    error('the mob pair must win')
end

function effectObject.onMobLose(owner, effect, actionContainer)
    owner.clearEnmityLock()
end

return effectObject
