-----------------------------------
-- func: director status [path] | signal <name>
-- desc: Reports the actor id, run id and guildleve id of a director, by script path or the caller's content director. signal (GM level 4) raises a signal the caller's own content declares for testing, such as win.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 1,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('director', 'status [path] | signal <name>')

local function report(player, path)
    local director
    if path ~= '' then
        director = player:getDirector(path)
        if director == nil then
            bahamut.gmCommands.error(player, 'director', string.format('No director with path "%s" is attached to you.', path))
            return
        end
    else
        director = bahamut.gmCommands.contentDirector(player)
        if director == nil then
            bahamut.gmCommands.error(player, 'director', 'No content director was found for you. Give a director path.')
            return
        end
    end

    local runId = director.runId
    local message = string.format('Director %s: actor id 0x%X, %s', path ~= '' and path or '(content)', director.actorId,
        runId ~= nil and runId ~= 0 and string.format('run %d', runId) or 'no run registered')
    if director.guildleveId ~= nil then
        message = message .. string.format(', guildleve %d', director.guildleveId)
    end

    bahamut.gmCommands.info(player, 'director', message .. '.')
end

-- Only a signal the content declares goes out, never a raw name. The signal
-- resumes the caller's own parked wait, so a run's owner is the one who can
-- raise it.
local function signal(player, name)
    if not bahamut.gmCommands.requireGmLevel(player, 'director', 'signal', 4) then
        return
    end

    if name == '' then
        fail(player, 'A signal name is required.')
        return
    end

    local privateArea = player:getPrivateArea()
    if privateArea == nil then
        bahamut.gmCommands.error(player, 'director', 'The caller is not inside content.')
        return
    end

    local signals = bahamut.gmCommands.contentSignals(player)
    if signals == nil then
        bahamut.gmCommands.error(player, 'director', string.format("Content '%s' has no test surface.", privateArea.name))
        return
    end

    local declared = signals[string.lower(name)]
    if declared == nil then
        local names = {}
        for declaredName in pairs(signals) do
            names[#names + 1] = declaredName
        end

        table.sort(names)
        bahamut.gmCommands.error(player, 'director', string.format("Content '%s' declares no signal '%s'. Declared: %s.",
            privateArea.name, name, table.concat(names, ', ')))
        return
    end

    if not player:ownsContentArea() then
        bahamut.gmCommands.error(player, 'director', "Only the run's owner can signal it.")
        return
    end

    sendSignal(declared)
    bahamut.gmCommands.info(player, 'director', string.format("Requested signal '%s' for %s.",
        string.lower(name), privateArea.name))
end

function commandObject.onTrigger(player, argument)
    local verb, rest = string.match(argument or '', '^%s*(%S+)%s*(.-)%s*$')
    if verb == nil then
        fail(player, 'A director verb is required.')
        return
    end

    local lowered = string.lower(verb)
    if lowered == 'status' then
        report(player, rest)
    elseif lowered == 'signal' then
        signal(player, rest)
    else
        fail(player, string.format('Unknown director verb "%s".', verb))
    end
end

return commandObject
