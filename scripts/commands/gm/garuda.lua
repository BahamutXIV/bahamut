-----------------------------------
-- func: garuda pull | garuda damage <percent> | garuda hp <permille> | garuda move <move>
-- desc: Steers a running Garuda fight: pulls Garuda onto the caller, raises the damage she takes, sets her HP per mille or makes her use a move next.
-----------------------------------

require('instances/quests/The_Howling_Eye/garuda')

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local moveList         =
    'wheel|slipstream|downburst|song|shriek|plumes|aerial|final|west|south|mirage|converge|nowind|rockhit'

local fail             = bahamut.gmCommands.usageReporter('garuda', 'pull | damage <percent> | hp <permille> | move <' .. moveList .. '>')

-- aerial starts the big Plumage before Aerial Blast and Aerial Blast itself after it;
-- final, west, south and mirage start the final patterns whatever the version.
local moves            =
{
    wheel = true,
    slipstream = true,
    downburst = true,
    song = true,
    shriek = true,
    plumes = true,
    aerial = true,
    final = true,
    west = true,
    south = true,
    mirage = true,
    converge = true,
    nowind = true,
    rockhit = true,
}

function commandObject.onTrigger(player, argument)
    local verb, value
    if argument ~= nil then
        verb, value = string.match(argument, '^%s*(%S+)%s*(.-)%s*$')
    end

    if verb == 'pull' then
        bahamut.garuda.requestPull(player.actorId)
    elseif verb == 'damage' then
        local percent = tonumber(value)
        if percent == nil or percent < 0 or percent > 100000 then
            fail(player, 'Damage taken up must be from 0 to 100000 percent' .. bahamut.gmCommands.got(value) .. '.')
            return
        end

        bahamut.garuda.request({ damageTakenUp = math.floor(percent) })
    elseif verb == 'hp' then
        local permille = tonumber(value)
        if permille == nil or permille < 1 or permille > 1000 then
            fail(player, 'HP per mille must be from 1 to 1000' .. bahamut.gmCommands.got(value) .. '.')
            return
        end

        bahamut.garuda.request({ hp = math.floor(permille) })
    elseif verb == 'move' then
        if moves[value] == nil then
            fail(player, value == '' and 'A move is required. Use ' .. moveList .. '.'
                or string.format('Unknown move "%s". Use %s.', value, moveList))
            return
        end

        bahamut.garuda.request({ move = value })
    else
        fail(player, verb == nil and 'A verb is required. Use pull, damage, hp, or move.'
            or string.format('Unknown verb "%s". Use pull, damage, hp, or move.', verb))
        return
    end

    bahamut.gmCommands.info(player, 'garuda', 'Queued for the next fight tick.')
end

return commandObject
