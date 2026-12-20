-----------------------------------
-- func: sendparty <leader> | <player|zone|to:shortcut>
-- desc: Sends each member of the leader's party to a player, a zone, or a named shortcut. Members on another map process are reported, not moved.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 4,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('sendparty', '<leader> | <player|zone|to:shortcut>')

-- Resolves the destination to a move function and the name that reports it, in
-- the order shortcut, player on this map process, zone. Returns nil and the
-- refusal sentence when it names none of them or a player in content.
local function resolveDestination(player, text)
    local worldManager = getWorldManager()
    local shortcutName = string.match(string.lower(text), '^to:(.*)$')
    if shortcutName ~= nil then
        local destination = bahamut.teleport.id[string.upper(shortcutName)]
        if bahamut.teleport.destination[destination] == nil then
            return nil, string.format('Unknown location "%s". Use !zone locations to list them.', shortcutName)
        end

        return function(member)
            bahamut.teleport.to(member, destination)
        end, text
    end

    local destinationPlayer = worldManager:getPCInWorld(text)
    if destinationPlayer ~= nil then
        if bahamut.gmCommands.inContentOrPrivateArea(player, destinationPlayer) then
            return nil, string.format('%s is in content or a private area.', destinationPlayer:getName())
        end

        -- The world also refuses a move to a player while the caller stands in
        -- content or a private area.
        if bahamut.gmCommands.inContentOrPrivateArea(player, player) then
            return nil, 'Leave the duty or private area first.'
        end

        return function(member)
            worldManager:movePlayerToActor(member, destinationPlayer)
        end, destinationPlayer:getName(), destinationPlayer
    end

    local zoneId = bahamut.gmCommands.zoneDestination(text)
    if zoneId == nil then
        return nil, string.format('Destination "%s" is not a shortcut, player or zone.', text)
    end

    return function(member)
        bahamut.gmCommands.moveToZone(member, zoneId)
    end, string.format('zone %d', zoneId)
end

function commandObject.onTrigger(player, argument)
    local argumentText = bahamut.gmCommands.trim(argument or '')
    if argumentText == '' then
        fail(player, 'A leader and a destination are required.')
        return
    end

    local separator = string.find(argumentText, '|', 1, true)
    if separator == nil or string.find(argumentText, '|', separator + 1, true) ~= nil then
        fail(player, 'Separate the leader and destination with exactly one "|".')
        return
    end

    local leaderName = bahamut.gmCommands.trim(string.sub(argumentText, 1, separator - 1))
    local destinationText = bahamut.gmCommands.trim(string.sub(argumentText, separator + 1))
    if leaderName == '' or destinationText == '' or not bahamut.gmCommands.isPlainText(leaderName) or not bahamut.gmCommands.isPlainText(destinationText) then
        fail(player, 'Leader and destination must be plain printable ASCII text.')
        return
    end

    local roster = bahamut.gmCommands.partyRoster(player, 'sendparty', leaderName)
    if roster == nil then
        return
    end

    local move, label, destinationPlayer = resolveDestination(player, destinationText)
    if move == nil then
        bahamut.gmCommands.error(player, 'sendparty', label)
        return
    end

    local moved, refused = 0, 0
    for _, entry in ipairs(roster.members) do
        if destinationPlayer ~= nil and entry.actorId == destinationPlayer.actorId then
            bahamut.gmCommands.info(player, 'sendparty',
                string.format('%s is the destination.', destinationPlayer:getName()))
        else
            local member, problem = bahamut.gmCommands.partyMember(player, entry)
            if member ~= nil then
                problem = bahamut.gmCommands.partyMoveProblem(player, member)
            end

            if problem ~= nil then
                bahamut.gmCommands.error(player, 'sendparty', problem)
                refused = refused + 1
            else
                move(member)
                bahamut.gmCommands.info(player, 'sendparty',
                    string.format('Requested moving %s to %s.', member:getName(), label))
                moved = moved + 1
            end
        end
    end

    bahamut.gmCommands.info(player, 'sendparty', string.format('Requested %d moves, refused %d.', moved, refused))
end

return commandObject
