-----------------------------------
-- Utils
-- Pure-Lua stateless helpers force-loaded before globals: math/geometry
-- helpers. No entity or engine state.
-----------------------------------

bahamut                        = bahamut or {}
bahamut.utils                  = bahamut.utils or {}

bahamut.utils.MAX_UINT16       = 65535
bahamut.utils.MAX_UINT32       = 4294967295
bahamut.utils.MIN_INT32        = -2147483648
bahamut.utils.MAX_INT32        = 2147483647
-- Largest whole number a Lua 5.1 double holds exactly; native 64-bit fields
-- fed from Lua stop here.
bahamut.utils.MAX_SAFE_INTEGER = 9007199254740991

function bahamut.utils.isFinite(value)
    return value == value and value ~= math.huge and value ~= -math.huge
end

function bahamut.utils.horizontalDistance(ax, az, bx, bz)
    local dx = ax - bx
    local dz = az - bz
    return math.sqrt(dx * dx + dz * dz)
end

function bahamut.utils.hasLivePosition(actor)
    return actor and not (actor.positionX == 0 and actor.positionY == 0 and actor.positionZ == 0)
end

function bahamut.utils.getRandomPointInBand(originX, originY, minRadius, maxRadius)
    local angle = math.random() * math.pi * 2
    local radius = (math.sqrt(math.random()) * (maxRadius - minRadius)) + minRadius
    local x = radius * math.cos(angle)
    local y = radius * math.sin(angle)
    return { x = x + originX, y = y + originY }
end

function bahamut.utils.getAngleFacing(x, y, targetX, targetY)
    local angle = math.atan2(targetX - x, targetY - y)
    return angle
end

function bahamut.utils.clamp(val, lower, upper)
    -- swap if boundaries supplied the wrong way
    if lower > upper then
        lower, upper = upper, lower
    end

    return math.max(lower, math.min(upper, val))
end
