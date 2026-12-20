-----------------------------------
-- Sanguine Rite III
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onGain(owner, effect, actionContainer)
    local amount = 25

    owner.addMod(bahamut.modifier.DAMAGE_TAKEN_DOWN, amount)
end

function effectObject.onLose(owner, effect, actionContainer)
    local amount = 25

    owner.subtractMod(bahamut.modifier.DAMAGE_TAKEN_DOWN, amount)
end

-- After phase: 30 percent of the final hit returns as MP with the recovery row.
-- Rite III runs ahead of Rite II when both are held.
function effectObject.onDamageTaken(effect, hit, requests)
    requests.restoreMp(math.floor(hit.amount * 0.30), true)
end

return effectObject
