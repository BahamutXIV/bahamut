-----------------------------------
-- func: checkinstance [player]
-- desc: Reports a player's content group, private area, zone and director. The caller's report adds the content area run and roster counts.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 1,
    parameters = 's',
}

-- Another player's report comes from getContentState; the area roster is read
-- through the caller's own handles only.
local function reportOther(player, target)
    local state = target:getContentState()
    local groupId = state.contentGroupId or 0
    if groupId == 0 and state.privateAreaName == nil then
        bahamut.gmCommands.info(player, 'checkinstance',
            string.format('%s is not in content (zone %d).', target:getName(), state.zoneId))
        return
    end

    bahamut.gmCommands.info(player, 'checkinstance', string.format(
        '%s: content group %d, %s, zone %d.', target:getName(), groupId,
        state.privateAreaName and string.format('private area %s (type %d)', state.privateAreaName,
            state.privateAreaType)
        or 'no private area',
        state.zoneId))

    if state.directorActorId == nil then
        bahamut.gmCommands.info(player, 'checkinstance', 'No director was found for this content.')
        return
    end

    bahamut.gmCommands.info(player, 'checkinstance', string.format('Director 0x%X, %s, run %d.',
        state.directorActorId, state.directorPath, state.directorRunId or 0))
end

-- area:getPlayers() is an iterator natively and area:getMobs() a list.
function commandObject.onTrigger(player, argument)
    local targetName = string.match(argument or '', '^%s*(.-)%s*$')
    local target, refusal = bahamut.gmCommands.resolveLocalPlayer(player, targetName ~= '' and targetName or nil)
    if target == nil then
        bahamut.gmCommands.error(player, 'checkinstance', refusal)
        return
    end

    if target.actorId ~= player.actorId then
        reportOther(player, target)
        return
    end

    local groupId = player:getContentGroupId()
    local privateArea = player:getPrivateArea()
    if groupId == 0 and privateArea == nil then
        bahamut.gmCommands.info(player, 'checkinstance',
            string.format('%s is not in content (zone %d).', player:getName(), player:getZoneId()))
        return
    end

    bahamut.gmCommands.info(player, 'checkinstance', string.format(
        '%s: content group %d, %s, zone %d.', player:getName(), groupId,
        privateArea and string.format('private area %s (type %d)', privateArea.name, privateArea.type)
        or 'no private area',
        player:getZoneId()))

    local director = bahamut.gmCommands.contentDirector(player)
    if director == nil then
        bahamut.gmCommands.info(player, 'checkinstance', 'No director was found for this content.')
        return
    end

    local area = director.contentAreaId ~= nil and player:getZone():getContentArea(director.contentAreaId) or nil
    -- A raid participant's area handle reads run 0; the director keeps the run.
    local run = area and area.runId ~= 0 and area.runId or director.runId
    local directorText = string.format('Director 0x%X, %s', director.actorId,
        run ~= nil and run ~= 0 and string.format('run %d', run) or 'no run registered')
    if area == nil then
        bahamut.gmCommands.info(player, 'checkinstance', directorText .. '.')
        return
    end

    bahamut.gmCommands.info(player, 'checkinstance', string.format('%s, %d hostile mobs.',
        directorText, #area:getMobs()))
end

return commandObject
