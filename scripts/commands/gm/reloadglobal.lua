-----------------------------------
-- func: reloadglobal <global>
-- desc: Reloads one script under scripts/globals through the Lua reloader.
--       The builder aliases map to quest paths that reloadGlobal rejects.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 4,
    parameters = 'ss',
}

-- The builder aliases map to quest paths that reloadGlobal rejects.
local movedBuilders    =
{
    it_kills_with_fire = 'quests/grand_company/common/it_kills_with_fire.lua',
    in_for_garuda_wakening = 'quests/grand_company/common/in_for_garuda_wakening.lua',
}

local fail             = bahamut.gmCommands.usageReporter('reloadglobal', '<global>')

function commandObject.onTrigger(player, globalName, extraArgument)
    if globalName == nil or globalName == '' then
        fail(player, 'A global script name is required.')
        return
    end

    if extraArgument ~= nil then
        fail(player, string.format('Unexpected extra argument "%s". Only one scripts/globals name is accepted.',
            extraArgument))
        return
    end

    if string.find(globalName, '[/\\:]') ~= nil or string.find(globalName, '..', 1, true) ~= nil then
        fail(player, string.format('Global name "%s" must not contain a path. Give a name under scripts/globals.',
            globalName))
        return
    end

    local scriptName = string.gsub(globalName, '%.lua$', '')
    if scriptName == '' then
        fail(player, 'A global script name is required.')
        return
    end

    local scriptPath = movedBuilders[scriptName] or ('globals/' .. scriptName .. '.lua')
    player:reloadGlobal(scriptPath)
    bahamut.gmCommands.info(player, 'reloadglobal', string.format('Reload requested for %s.', scriptPath))
end

return commandObject
