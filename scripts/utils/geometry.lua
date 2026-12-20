-----------------------------------
-- Geometry
-- Pure position and angle conversions. An actor position is a 0-indexed
-- { x, y, z } table.
-----------------------------------

bahamut = bahamut or {}
bahamut.utils = bahamut.utils or {}

-- The rotation that faces from one XZ point toward another, wrapped into
-- [-pi, pi].
function bahamut.utils.faceRotation(fromX, fromZ, toX, toZ)
    local rotation = math.pi - math.atan2(fromZ - toZ, fromX - toX) + math.pi / 2
    while rotation > math.pi do rotation = rotation - 2 * math.pi end

    while rotation < -math.pi do rotation = rotation + 2 * math.pi end

    return rotation
end

-- Whether a position stands within yTolerance of post.y and radius of post on
-- the XZ plane.
function bahamut.utils.withinPost(position, post, radius, yTolerance)
    return math.abs(position[1] - post.y) <= yTolerance and
        (position[0] - post.x) ^ 2 + (position[2] - post.z) ^ 2 <= radius ^ 2
end
