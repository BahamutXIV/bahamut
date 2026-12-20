-----------------------------------
-- func: cutscene <catalog-name>
-- desc: Plays an allowlisted cutscene through its quest and director context.
-- WARNING: interrupting a progressed event wedges the client event machine.
-- No server-side recovery exists; !release does not clear it; relog.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('cutscene', '<catalog-name>')

function commandObject.onTrigger(player, catalogName)
    local entry = bahamut.instance.cutscenes[catalogName]
    if entry == nil then
        fail(player, catalogName == nil and 'A cutscene catalog name is required.'
            or string.format("Unknown cutscene catalog name '%s'.", tostring(catalogName)))
        return
    end

    local zoneId = player:getZoneId()
    if zoneId ~= entry.zoneId then
        fail(player, string.format(
            "Zone precondition failed: '%s' requires zone %d; current zone is %d.",
            catalogName, entry.zoneId, zoneId))
        return
    end

    local privateArea = player:getPrivateArea()
    if privateArea == nil or privateArea.name ~= entry.privateArea or
        privateArea.type ~= entry.privateAreaType then
        local current = 'none'
        if privateArea ~= nil then
            current = string.format('%s/%d', privateArea.name, privateArea.type)
        end

        fail(player, string.format(
            "Private-area precondition failed: '%s' requires %s/%d; current area is %s.",
            catalogName, entry.privateArea, entry.privateAreaType, current))
        return
    end

    local quest = player:getQuest(entry.questId)
    if quest == nil then
        fail(player, string.format(
            "Quest precondition failed: '%s' requires active quest %d.",
            catalogName, entry.questId))
        return
    end

    local phase = quest:getPhase()
    if phase ~= entry.questPhase then
        fail(player, string.format(
            "Quest-phase precondition failed: '%s' requires phase %d; current phase is %d.",
            catalogName, entry.questPhase, phase))
        return
    end

    local zone = player:getZone()
    if zone == nil then
        fail(player, string.format(
            'Director precondition failed: zone %d has no active zone object.', entry.zoneId))
        return
    end

    local director = zone:createDirector(entry.directorPath, false)
    if director == nil then
        fail(player, string.format(
            "Director precondition failed: could not create '%s'.", entry.directorPath))
        return
    end

    player:addDirector(director)
    director:startDirector(true)
    kickEventContinue(player, director, entry.eventName, true)
    callClientFunction(player, 'delegateEvent', player, quest, entry.functionName)
    player:endEvent()
end

return commandObject
