-----------------------------------
-- func: setplayerlevel [player] <level>
-- desc: Sets a player's active class level.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 4,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('setplayerlevel', '[player] <level>')

function commandObject.onTrigger(player, argument)
    if argument == nil then
        fail(player, 'A level is required.')
        return
    end

    local text = string.match(argument, '^%s*(.-)%s*$')
    local target = player
    local levelText = text
    local targetName, finalToken = string.match(text, '^(.-)%s+(%d+)$')
    if finalToken ~= nil then
        targetName = string.match(targetName, '^%s*(.-)%s*$')
        if targetName == '' then
            fail(player, 'A player name is required before the level.')
            return
        end

        target = getWorldManager():getPCInWorld(targetName)
        if target == nil then
            fail(player, bahamut.gmCommands.playerNotFound(targetName))
            return
        end

        levelText = finalToken
    end

    local level = tonumber(levelText)
    if level == nil or level ~= math.floor(level) or level < 1 or level > 50 then
        fail(player, 'Level must be a whole number from 1 to 50' .. bahamut.gmCommands.got(levelText) .. '.')
        return
    end

    getWorldManager():setPlayerLevel(target, level)
    bahamut.gmCommands.info(player, 'setplayerlevel',
        string.format("Requested %s's level set to %d.", target:getName(), level))
end

return commandObject
