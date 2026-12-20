-----------------------------------
-- Hawk's Eye
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    local accuracyMod = 0.1875

    if effect.getTier() == 2 then
        accuracyMod = 0.28125
    end

    local amountGained = math.floor(accuracyMod * owner.getMod(bahamut.modifier.ACCURACY))
    effect.setMagnitude(amountGained)
    owner.addMod(bahamut.modifier.ACCURACY, effect.getMagnitude())
end

function effectObject.onLose(owner, effect, actionContainer)
    owner.subtractMod(bahamut.modifier.ACCURACY, effect.getMagnitude())
end

return effectObject
