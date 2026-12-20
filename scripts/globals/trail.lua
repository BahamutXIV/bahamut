-----------------------------------
-- Trail
-- Followers that walk a scripted NPC along authored corners: a cursor in horizontal
-- yalms along the polyline, with y and facing taken from the segment it is on.
-----------------------------------

bahamut = bahamut or {}
bahamut.trail = bahamut.trail or {}

function bahamut.trail.new(corners)
    assert(type(corners) == 'table' and #corners >= 2, 'bahamut.trail.new needs at least two corners')
    local distances = { 0.0 }
    for index, corner in ipairs(corners) do
        assert(type(corner.x) == 'number' and type(corner.y) == 'number' and type(corner.z) == 'number',
            'bahamut.trail.new corner ' .. index .. ' needs numeric x, y and z')
        if index > 1 then
            local previous = corners[index - 1]
            distances[index] = distances[index - 1] +
                bahamut.utils.horizontalDistance(previous.x, previous.z, corner.x, corner.z)
        end
    end

    return { corners = corners, distances = distances, length = distances[#corners], cursor = 0.0 }
end

local function segmentLength(follower, index)
    return follower.distances[index + 1] - follower.distances[index]
end

-- A zero-length segment keeps the facing of the nearest real one.
local function segmentRotation(follower, index)
    local corners = follower.corners
    for offset = 0, #corners do
        for _, candidate in ipairs({ index - offset, index + offset }) do
            if candidate >= 1 and candidate < #corners and segmentLength(follower, candidate) > 0 then
                local from, to = corners[candidate], corners[candidate + 1]
                return math.atan2(to.x - from.x, to.z - from.z)
            end
        end
    end

    return 0.0
end

function bahamut.trail.pointAt(follower, distance)
    local corners = follower.corners
    local d = bahamut.utils.clamp(distance, 0.0, follower.length)
    local index = #corners - 1
    for candidate = 1, #corners - 1 do
        if follower.distances[candidate + 1] >= d then
            index = candidate
            break
        end
    end

    local from, to = corners[index], corners[index + 1]
    local span = segmentLength(follower, index)
    local t = span > 0 and (d - follower.distances[index]) / span or 0.0
    return from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, from.z + (to.z - from.z) * t,
        segmentRotation(follower, index)
end

function bahamut.trail.advance(follower, step, stopAt)
    local limit = bahamut.utils.clamp(stopAt or follower.length, 0.0, follower.length)
    follower.cursor = math.max(follower.cursor, math.min(follower.cursor + math.max(step, 0.0), limit))
    local x, y, z, rotation = bahamut.trail.pointAt(follower, follower.cursor)
    return x, y, z, rotation, follower.cursor >= limit
end

-- Within this many yalms two readings tie: an out-and-back leg is equidistant from both legs.
local tieTolerance = 0.5

function bahamut.trail.project(follower, x, z, fromDistance, toDistance, preferDistance)
    local to = bahamut.utils.clamp(toDistance or follower.length, 0.0, follower.length)
    local from = math.min(bahamut.utils.clamp(fromDistance or 0.0, 0.0, follower.length), to)
    local corners = follower.corners
    local readings = {}
    local bestOffset
    for index = 1, #corners - 1 do
        local start, finish = follower.distances[index], follower.distances[index + 1]
        if finish >= from and start <= to then
            local a, b = corners[index], corners[index + 1]
            local span = finish - start
            local t = 0.0
            if span > 0 then
                t = bahamut.utils.clamp(((x - a.x) * (b.x - a.x) + (z - a.z) * (b.z - a.z)) / (span * span), 0.0, 1.0)
            end

            local along = bahamut.utils.clamp(start + span * t, from, to)
            local px, _, pz = bahamut.trail.pointAt(follower, along)
            local offset = bahamut.utils.horizontalDistance(x, z, px, pz)
            readings[#readings + 1] = { along = along, offset = offset }
            if bestOffset == nil or offset < bestOffset then
                bestOffset = offset
            end
        end
    end

    -- The window always overlaps a segment, so readings is never empty.
    local best
    for _, reading in ipairs(readings) do
        if preferDistance == nil then
            if best == nil and reading.offset == bestOffset then
                best = reading
            end
        elseif reading.offset <= bestOffset + tieTolerance and
            (best == nil or math.abs(reading.along - preferDistance) < math.abs(best.along - preferDistance)) then
            best = reading
        end
    end

    return best.along, best.offset
end

return bahamut.trail
