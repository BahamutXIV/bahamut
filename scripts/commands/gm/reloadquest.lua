-----------------------------------
-- func: reloadquest <quest>
-- desc: Reloads the script file that defines one quest, on this map process only.
-----------------------------------

---@type BahamutGmCommand
local commandObject = {}

commandObject.cmdprops =
{
    permission = 4,
    parameters = 's',
}

local fail = bahamut.gmCommands.usageReporter('reloadquest', '<quest>')

local scriptsPrefix = 'scripts/'
local questsPrefix = 'quests/'

-- questId -> scripts-relative path of the last reload attempt.
local reloadedPaths = {}

function commandObject.onTrigger(player, questArgument)
    if questArgument == nil or questArgument == '' then
        fail(player, 'A quest name or id is required.')
        return
    end

    local _, questId = bahamut.gmCommands.resolveQuest(questArgument)
    if questId == nil then
        fail(player, string.format('Unknown quest "%s".', questArgument))
        return
    end

    local label = bahamut.gmCommands.questLabel(questId)
    local definition = Quest.getByQuestId(questId)
    local scriptPath
    if definition == nil then
        -- A failed reload unregisters the quest, so a retry uses the path of the last attempt.
        scriptPath = reloadedPaths[questId]
    else
        local source = definition._source
        if type(source) ~= 'string' or string.sub(source, 1, #scriptsPrefix) ~= scriptsPrefix then
            bahamut.gmCommands.error(player, 'reloadquest',
                string.format('Quest %s has no script file to reload.', label))
            return
        end

        scriptPath = string.sub(source, #scriptsPrefix + 1)
        if string.sub(scriptPath, 1, #questsPrefix) ~= questsPrefix then
            bahamut.gmCommands.error(player, 'reloadquest',
                string.format('Quest %s is defined in %s, outside scripts/quests.', label, source))
            return
        end
    end

    if scriptPath == nil then
        bahamut.gmCommands.error(player, 'reloadquest',
            string.format('Quest %s has no script file to reload.', label))
        return
    end

    reloadedPaths[questId] = scriptPath
    -- The reply comes from the native reload, in this command's name.
    player:reloadScript('reloadquest', scriptPath)
end

return commandObject
