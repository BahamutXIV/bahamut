-----------------------------------
-- func: party invite <player> | join <leader> | kick <player> | leader <player> | leave | disband | form <leader> | <member> | <member>...
-- desc: Sends a party request to the world as the caller, as the party menu does. The world validates and answers it. form invites each member as the caller and needs GM level 4.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('party',
    'invite <player> | join <leader> | kick <player> | leader <player> | leave | disband'
    .. ' | form <leader> | <member> | <member>...')

-- Each verb names the world request it sends and the sentence that reports it.
local verbs            =
{
    invite  = { request = 'requestWorldPartyInvite', needsTarget = true, report = 'a party invite to %s' },
    join    = { request = 'requestWorldPartyJoin', needsTarget = true, report = 'joining the party of %s' },
    kick    = { request = 'requestWorldPartyKick', needsTarget = true, report = 'removing %s from the party' },
    leader  = { request = 'requestWorldPartyPromote', needsTarget = true, report = 'making %s the party leader' },
    leave   = { request = 'requestWorldPartyLeave', needsTarget = false, report = 'leaving the party' },
    disband = { request = 'requestWorldPartyDisband', needsTarget = false, report = 'disbanding the party' },
}

local function trim(value)
    return string.match(value, '^%s*(.-)%s*$')
end

-- The invite request is sent as the dispatching player whatever handle it is
-- given, so the leader must be the caller. Every invite still needs acceptance.
local function form(player, text)
    if not bahamut.gmCommands.requireGmLevel(player, 'party', 'form', 4) then
        return
    end

    if string.find(text, '%c') ~= nil then
        fail(player, 'A player name cannot hold control characters.')
        return
    end

    local names = {}
    for piece in string.gmatch(text .. '|', '([^|]*)|') do
        table.insert(names, trim(piece))
    end

    if #names < 2 then
        fail(player, 'A leader and at least one member are required.')
        return
    end

    for _, name in ipairs(names) do
        if name == '' then
            fail(player, 'A leader or member name is empty. Separate names with "|".')
            return
        end
    end

    local leaderName = table.remove(names, 1)
    if string.lower(leaderName) ~= string.lower(player:getName()) then
        bahamut.gmCommands.error(player, 'party',
            string.format('Invites are sent as you, so the leader must be %s.', player:getName()))
        return
    end

    local worldManager = getWorldManager()
    for _, name in ipairs(names) do
        worldManager:requestWorldPartyInvite(player, name)
        bahamut.gmCommands.info(player, 'party', string.format('Requested a party invite to %s.', name))
    end

    bahamut.gmCommands.info(player, 'party',
        string.format('Requested %d invites. Each member must still accept.', #names))
end

function commandObject.onTrigger(player, argument)
    local verbName, targetName = string.match(argument or '', '^%s*(%S+)%s*(.-)%s*$')
    if verbName == nil then
        fail(player, 'A party verb is required.')
        return
    end

    if string.lower(verbName) == 'form' then
        form(player, targetName)
        return
    end

    local verb = verbs[string.lower(verbName)]
    if verb == nil then
        fail(player, string.format('Unknown party verb "%s".', verbName))
        return
    end

    if verb.needsTarget and targetName == '' then
        fail(player, string.format('"%s" needs a player name.', string.lower(verbName)))
        return
    end

    if not verb.needsTarget and targetName ~= '' then
        fail(player, string.format('"%s" takes no player name.', string.lower(verbName)))
        return
    end

    if string.find(targetName, '%c') ~= nil then
        fail(player, 'A player name cannot hold control characters.')
        return
    end

    local worldManager = getWorldManager()
    if verb.needsTarget then
        worldManager[verb.request](worldManager, player, targetName)
        bahamut.gmCommands.info(player, 'party', 'Requested ' .. string.format(verb.report, targetName) .. '.')
    else
        worldManager[verb.request](worldManager, player)
        bahamut.gmCommands.info(player, 'party', 'Requested ' .. verb.report .. '.')
    end
end

return commandObject
