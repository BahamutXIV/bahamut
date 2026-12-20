-----------------------------------
-- func: zone <zone id or name> [x y z] | to:<shortcut> | locations
-- desc: Teleports to a zone, explicit position, or named shortcut.
-- A name may hold spaces. Three finite numbers at the end are the position.
-- An auto-translate place selection may stand in for the zone id or name.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 2,
    parameters = 'rs',
}

local fail             = bahamut.gmCommands.usageReporter('zone', '<zone id or name> [x y z] | to:<shortcut> | locations')

local function sendLocations(player)
    local names = {}
    for name in pairs(bahamut.teleport.id) do
        table.insert(names, name)
    end

    table.sort(names)

    for _, name in ipairs(names) do
        bahamut.gmCommands.info(player, 'zone', name)
    end
end

local function goToShortcut(player, name)
    local destination = bahamut.teleport.id[string.upper(name)]
    local entry = bahamut.teleport.destination[destination]
    if entry == nil then
        bahamut.gmCommands.error(player, 'zone',
            string.format('Unknown location "%s". Use !zone locations to list them.', name))
        return
    end

    if player:getContentGroupId() ~= 0 then
        bahamut.gmCommands.error(player, 'zone', 'Leave the duty first.')
        return
    end

    if bahamut.gmCommands.refuseUnreadyMove(player, 'zone') then
        return
    end

    bahamut.teleport.to(player, destination)
end

-- Refusals name the decoded {category, key} numbers, never control bytes.
local function placeZoneOrRefuse(player, control)
    local zoneId, reason, candidates = bahamut.autoTranslate.placeZone(control)
    if zoneId ~= nil then
        return zoneId
    end

    local key = tostring(control.key)
    if reason == 'ambiguous' then
        bahamut.gmCommands.error(player, 'zone', string.format('Auto-translate place %s matches zones %s. Use !zone <id>.',
            key, table.concat(candidates, ', ')))
    elseif reason == 'unknown-place' then
        bahamut.gmCommands.error(player, 'zone', string.format('Auto-translate place %s has no zone.', key))
    else
        fail(player, string.format('Auto-translate selection [%s,%s] is not a place.', tostring(control.category), key))
    end

    return nil
end

local function finiteNumber(text)
    local value = tonumber(text)
    if value ~= nil and value == value and math.abs(value) < math.huge then
        return value
    end

    return nil
end

local function readCoordinates(text)
    local x, y, z = string.match(text, '^(%S+)%s+(%S+)%s+(%S+)$')
    x, y, z = finiteNumber(x), finiteNumber(y), finiteNumber(z)
    if x ~= nil and y ~= nil and z ~= nil then
        return { x, y, z }
    end

    return nil
end

-- Resolves a typed zone name or id. A name shared by several zones is refused
-- with its candidates. Returns nil for an unknown name.
local function zoneIdFromText(player, name)
    local zoneId = tonumber(name)
    if zoneId ~= nil then
        return zoneId
    end

    local candidates
    zoneId, candidates = getWorldManager():getZoneIdByName(name)
    if zoneId ~= nil and zoneId ~= 0 then
        return zoneId
    end

    if candidates ~= nil then
        bahamut.gmCommands.error(player, 'zone', string.format('Zone "%s" matches IDs %s. Use an ID.',
            name, table.concat(candidates, ', ')))
    end

    return nil, candidates ~= nil
end

function commandObject.onTrigger(player, zoneArg, tail)
    if zoneArg == nil then
        fail(player, 'A zone id or name is required.')
        return
    end

    local zoneId, coordinates
    if type(zoneArg) == 'table' then
        zoneId = placeZoneOrRefuse(player, zoneArg)
        if zoneId == nil then
            return
        end
    else
        local word, rest   = string.match(zoneArg, '^(%S*)%s*(.-)$')
        local lowered      = string.lower(word)
        local shortcutName = lowered:match('^to:(.*)$')
        if lowered == 'locations' or shortcutName ~= nil then
            if rest ~= '' or tail ~= nil then
                fail(player, 'to:<shortcut> and locations do not take coordinates.')
            elseif shortcutName ~= nil then
                goToShortcut(player, shortcutName)
            else
                sendLocations(player)
            end

            return
        end

        -- The name runs to the end of the text unless three finite numbers end it.
        local name = zoneArg
        if tail == nil then
            local head, lastThree = string.match(zoneArg, '^(.-)%s+(%S+%s+%S+%s+%S+)$')
            coordinates = lastThree ~= nil and readCoordinates(lastThree) or nil
            if coordinates ~= nil then
                name = head
            end
        end

        local ambiguous
        zoneId, ambiguous = zoneIdFromText(player, name)
        if zoneId == nil then
            if ambiguous then
                return
            end

            if coordinates == nil and string.find(zoneArg, '%s') ~= nil and
                finiteNumber(string.match(zoneArg, '(%S+)$')) ~= nil then
                fail(player, 'Coordinates must be three finite numbers: x y z.')
            else
                fail(player, string.format('Unknown zone "%s".', name))
            end

            return
        end
    end

    if tail ~= nil then
        coordinates = readCoordinates(tail)
        if coordinates == nil then
            fail(player, 'Coordinates must be three finite numbers: x y z.')
            return
        end
    end

    local worldManager = getWorldManager()

    if zoneId < 1 or zoneId > 4294967295 or zoneId % 1 ~= 0 then
        fail(player, 'Zone id must be a whole number from 1 to 4294967295' .. bahamut.gmCommands.got(zoneId) .. '.')
        return
    end

    local allCoords = coordinates ~= nil
    local destX, destY, destZ = 0, 0, 0
    if allCoords then
        destX, destY, destZ = coordinates[1], coordinates[2], coordinates[3]
    end

    local pos = player:getPos()

    if zoneId == pos[4] and allCoords then
        if bahamut.gmCommands.refuseUnreadyMove(player, 'zone') then
            return
        end

        -- Same-zone moves preserve facing and ignore duty state.
        worldManager:movePlayerInZone(player, destX, destY, destZ, pos[3], bahamut.spawn.NO_ANIM1)
        return
    end

    if player:getContentGroupId() ~= 0 then
        bahamut.gmCommands.error(player, 'zone', 'Leave the duty first.')
        return
    end

    if worldManager:getArea(zoneId) == nil then
        bahamut.gmCommands.error(player, 'zone', string.format('Unknown zone %d.', zoneId))
        return
    end

    if bahamut.gmCommands.refuseUnreadyMove(player, 'zone') then
        return
    end

    if not allCoords then
        local entranceId = worldManager:getZoneEntranceId(zoneId)
        if entranceId ~= nil and entranceId ~= 0 then
            worldManager:changeZone(player, entranceId)
            return
        end
    end

    worldManager:changeZone(player, nil, 0, bahamut.spawn.ANIM1, destX, destY, destZ, 0.000, zoneId)
end

return commandObject
