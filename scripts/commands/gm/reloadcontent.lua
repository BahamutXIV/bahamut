-----------------------------------
-- func: reloadcontent <catalog-key>
-- desc: Reloads the content script of an !instance or !raid catalog key, and a raid's director script, on this map process only.
-----------------------------------

---@type BahamutGmCommand
local commandObject = {}

commandObject.cmdprops =
{
    permission = 4,
    parameters = 's',
}

local fail = bahamut.gmCommands.usageReporter('reloadcontent', '<catalog-key>')

local questsPrefix = 'scripts/quests/'
local instancePrefix = 'instances/quests/'

-- The content area name of a key, and for a raid the director class path.
-- A tutorial entry's quest director is a quest script and is not reloaded.
-- A quest raid whose quest is not registered returns that quest ID third.
local function findContent(key)
    local entry = bahamut.instance.entries[key]
    if entry ~= nil then
        return entry.contentName
    end

    local definition = bahamut.instanceRaid.defs[key]
    if definition ~= nil then
        return definition.areaName, definition.director
    end

    -- It Kills with Fire is a quest raid: its three company quests share one
    -- content area declaration, as !raid enters it.
    if key == bahamut.gmCommands.IFRIT_NORMAL_RAID then
        local questId = bahamut.itKillsWithFire.setup.questIds[1]
        local quest = Quest.getByQuestId(questId)
        if quest == nil then
            return nil, nil, questId
        end

        local area = quest.contentAreas.ifrit
        return area.content, area.director
    end

    return nil
end

-- A route file loads its fight helpers with require, which keeps them in
-- package.loaded. Dropping the helpers under the route's folder makes the
-- route's re-execution require them again.
local function dropFolderModules(route)
    local folder = string.match(route, '^(.*/)')
    if folder == nil then
        return
    end

    local prefix = instancePrefix .. folder
    local stale = {}
    for name in pairs(package.loaded) do
        if string.sub(name, 1, #prefix) == prefix then
            stale[#stale + 1] = name
        end
    end

    for _, name in ipairs(stale) do
        package.loaded[name] = nil
    end
end

function commandObject.onTrigger(player, catalogKey)
    if catalogKey == nil or catalogKey == '' then
        fail(player, 'A catalog key is required.')
        return
    end

    local contentName, directorPath, unregisteredQuest = findContent(string.lower(catalogKey))
    if unregisteredQuest ~= nil then
        bahamut.gmCommands.error(player, 'reloadcontent',
            bahamut.gmCommands.unregisteredQuestText(unregisteredQuest) .. '.')
        return
    end

    if contentName == nil then
        fail(player, string.format(
            'Unknown catalog key "%s". Use an !instance catalog key (!instance status lists them) or a !raid key (!raid list).',
            catalogKey))
        return
    end

    local route = bahamut.instance.lookup[contentName]
    dropFolderModules(route)

    -- The replies come from the native reloads, in this command's name.
    player:reloadScript('reloadcontent', instancePrefix .. route .. '.lua')
    if directorPath == nil then
        return
    end

    -- A quest file can register the director; that file reloads with !reloadquest.
    local director = bahamut.director._byClassPath[directorPath]
    local source = director ~= nil and director._source or nil
    if type(source) == 'string' and string.sub(source, 1, #questsPrefix) == questsPrefix then
        bahamut.gmCommands.info(player, 'reloadcontent', string.format(
            'Director %s is served by %s; use !reloadquest to reload it.', directorPath, source))
        return
    end

    player:reloadScript('reloadcontent', 'directors/' .. directorPath .. '.lua')
end

return commandObject
