-----------------------------------
-- func: behest status | signup | start | reset
-- desc: Runs a Behest verb at the caller's registered site, or at the nearest warden within reach.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 1,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('behest', 'status | signup | start | reset')

-- The GM level each verb needs; the file's permission is the lowest of them.
local verbLevels       =
{
    status = 1,
    signup = 3,
    start  = 3,
    reset  = 4,
}

function commandObject.onTrigger(player, argument)
    local verb, rest = string.match(argument or '', '^%s*(%S+)%s*(.-)%s*$')
    if verb == nil then
        fail(player, 'A behest verb is required.')
        return
    end

    verb = string.lower(verb)
    local level = verbLevels[verb]
    if level == nil then
        fail(player, string.format('Unknown behest verb "%s".', verb))
        return
    end

    if rest ~= '' then
        fail(player, string.format('"%s" takes no argument.', verb))
        return
    end

    if bahamut.gmCommands.requireGmLevel(player, 'behest', verb, level) then
        getWorldManager():gmBehest(verb)
    end
end

return commandObject
