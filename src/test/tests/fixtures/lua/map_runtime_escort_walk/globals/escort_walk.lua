local kMoveSpeed = 5.0     -- yalms per second (NPC run band)
local kTargetX = 100.0     -- demo waypoint
local kTargetZ = 0.0
local kArriveEpsilon = 0.1 -- stop ring

local entity = {}

function entity.onUpdate(self)
    local dx = kTargetX - self.positionX
    local dz = kTargetZ - self.positionZ
    local distance = math.sqrt(dx * dx + dz * dz)
    if distance <= kArriveEpsilon then
        return
    end

    local step = kMoveSpeed * self.elapsedSeconds
    if step > distance then
        step = distance
    end

    local fraction = step / distance
    self.positionX = self.positionX + dx * fraction
    self.positionZ = self.positionZ + dz * fraction
    self.rotation = math.atan2(dx, dz) -- face the waypoint
end

return entity
