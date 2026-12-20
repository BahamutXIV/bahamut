-----------------------------------
-- Mob: Papalymo
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onSpawn(ally)
    ally:SetMaxHP(69420)
    ally:setHP(ally:getMaxHP())
    ally.isAutoAttackEnabled = false
    ally.neutral = false
end

function entity.onCombatTick(ally, target, tick, contentGroupCharas)
    bahamut.ally.onCombatTick(ally, target, tick, contentGroupCharas)
end


function entity.onRoam(ally, contentGroupCharas)
    ally.detectionType = 0xFF
    ally.isMovingToSpawn = false
    ally.neutral = false
    ally.animationId = 0
    bahamut.ally.onCombatTick(ally, nil, nil, contentGroupCharas)
end


function entity.tryAggro(ally, contentGroupCharas)
    bahamut.ally.tryAggro(ally, contentGroupCharas)
end

return entity
