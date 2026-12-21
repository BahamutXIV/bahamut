-----------------------------------
-- Stoneskin
-----------------------------------

local effectObject = {}

-- The shield is one pool shared by every source, so gain and loss assign it
-- (addMod with the difference) rather than stack on it.
local function setShield(owner, amount)
    owner.addMod(bahamut.modifier.STONESKIN, amount - owner.getMod(bahamut.modifier.STONESKIN))
end

function effectObject.onGain(owner, effect, actionContainer)
    setShield(owner, math.min(effect.getMagnitude(), 2147483647))
end

function effectObject.onLose(owner, effect, actionContainer)
    setShield(owner, 0)
end

-- A mob holder assigns the pool; its loss erases whatever damage left of it.
function effectObject.onMobGain(owner, effect, actionContainer)
    owner.setMod(bahamut.modifier.STONESKIN, math.min(effect.getMagnitude(), 2147483647))
end

function effectObject.onMobLose(owner, effect, actionContainer)
    owner.setMod(bahamut.modifier.STONESKIN, 0)
end

-- Before phase, also for damage-over-time pulses: absorb from the shared pool
-- and clear the status when the pool is spent.
function effectObject.onDamageTaken(effect, hit, requests)
    local pool = hit.shieldPool
    if pool <= 0 then
        return
    end

    local absorbed = math.min(hit.amount, pool)
    local remaining = pool - absorbed
    requests.setShieldPool(remaining)
    requests.setAmount(hit.amount - absorbed)
    if remaining == 0 then
        requests.removeHolder()
    end
end

return effectObject
