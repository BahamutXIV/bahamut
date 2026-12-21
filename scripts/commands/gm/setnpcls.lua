-----------------------------------
-- func: setnpcls <index> <inactive|active|alert>
-- desc: Sets an NPC linkshell to inactive, active, or alert.
-----------------------------------

---@type BahamutGmCommand
local commandObject        = {}

commandObject.cmdprops     =
{
    permission = 3,
    parameters = 'is',
}

local npcLinkshellMaxIndex = 63
local states               =
{
    inactive = bahamut.npcLs.INACTIVE,
    active = bahamut.npcLs.ACTIVE,
    alert = bahamut.npcLs.ALERT,
}

local fail                 = bahamut.gmCommands.usageReporter('setnpcls', '<index> <inactive|active|alert>')

function commandObject.onTrigger(player, linkshellId, stateName)
    if linkshellId == nil or linkshellId < 0 or linkshellId > npcLinkshellMaxIndex then
        fail(player, 'Index must be from 0 to 63' .. bahamut.gmCommands.got(linkshellId) .. '.')
        return
    end

    local state = stateName ~= nil and states[string.lower(stateName)] or nil
    if state == nil then
        fail(player, stateName == nil and 'A state is required. Use inactive, active, or alert.'
            or string.format('Unknown state "%s". Use inactive, active, or alert.', stateName))
        return
    end

    player:setNpcLinkshellState(linkshellId, state)
    bahamut.gmCommands.info(player, 'setnpcls',
        string.format('Requested NPC linkshell index %d set to %s.', linkshellId, string.lower(stateName)))
end

return commandObject
