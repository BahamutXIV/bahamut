-----------------------------------
-- Protect II
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    local defenseBuff = math.floor(effect.getMagnitude() / 4.5)
    local magicDefenseBuff = 0

    owner.addMod(bahamut.modifier.DEFENSE, defenseBuff)

    magicDefenseBuff = math.floor(6.67 * effect.getMagnitude())
    for i = bahamut.modifier.FIRE_RESISTANCE, bahamut.modifier.WATER_RESISTANCE do
        owner.addMod(i, magicDefenseBuff)
    end
end

function effectObject.onLose(owner, effect, actionContainer)
    local defenseBuff = math.floor(effect.getMagnitude() / 4.5)
    local magicDefenseBuff = 0

    owner.subtractMod(bahamut.modifier.DEFENSE, defenseBuff)

    magicDefenseBuff = math.floor(6.67 * effect.getMagnitude())
    for i = bahamut.modifier.FIRE_RESISTANCE, bahamut.modifier.WATER_RESISTANCE do
        owner.subtractMod(i, magicDefenseBuff)
    end
end

return effectObject
