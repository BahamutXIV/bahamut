-----------------------------------
-- func: instance <catalog-name> | <private-area-name> <type> | status | win | fail | reset | cleanup
-- desc: Starts allowlisted content, warps into a private area, reports content status, or resolves an outcome. reset (GM level 4) aborts the caller's own abortable run through its onAbort hook.
-----------------------------------

---@type BahamutGmCommand
local commandObject            = {}

commandObject.cmdprops         =
{
    permission = 3,
    parameters = 'si',
}

local questActorPrefix         = bahamut.actorId.QUEST_MASK
local contentAreaClassPath     = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
local privateAreaNameMaxLength = 32

local fail                     = bahamut.gmCommands.usageReporter('instance',
    '<catalog-name> | <private-area-name> <type> | status | win | fail | reset | cleanup')

function commandObject.onTrigger(player, privateAreaName, privateAreaType)
    local outcome = privateAreaName and string.lower(privateAreaName) or nil
    if outcome == 'cleanup' then
        if privateAreaType ~= nil then
            fail(player, 'Tutorial cleanup does not take a private-area type.')
            return
        end

        if player:getContentGroupId() ~= 0 then
            fail(player, 'Leave the duty or relog before tutorial cleanup.')
            return
        end

        local questId = player:getCharVar(bahamut.instance.gmTutorialQuestVar)
        if questId == nil or questId == 0 then
            fail(player, 'The caller has no temporary tutorial quest to clean up.')
            return
        end

        local quest = player:getQuest(questId)
        if quest ~= nil then
            local questActor = getStaticActorById(questActorPrefix + questId)
            if questActor == nil then
                fail(player, string.format(
                    'Quest cleanup failed: quest actor %d is unavailable.', questId))
                return
            end

            player:abandonQuest(questActor)
        end

        player:setCharVar(bahamut.instance.gmTutorialQuestVar, 0)
        bahamut.gmCommands.info(player, 'instance', string.format(
            'Cleaned up temporary tutorial quest %d.', questId))
        return
    end

    if outcome == 'status' and privateAreaType == nil then

        local privateArea = player:getPrivateArea()
        if privateArea == nil then
            local names = {}
            for name in pairs(bahamut.instance.entries) do
                names[#names + 1] = name
            end

            table.sort(names)
            bahamut.gmCommands.info(player, 'instance', 'Not inside a private area. Catalog entries: '
                .. table.concat(names, ', ') .. '.')
            return
        end

        local entry = bahamut.instance.outcomes[privateArea.name]
        bahamut.gmCommands.info(player, 'instance', string.format(
            'Private area %s (type %d): forced win %s, forced fail %s.', privateArea.name, privateArea.type,
            entry ~= nil and entry.winSignal ~= nil and 'allowed' or 'not allowed',
            entry ~= nil and entry.canFail and 'allowed' or 'not allowed'))
        return
    end

    if outcome == 'reset' then
        if not bahamut.gmCommands.requireGmLevel(player, 'instance', 'reset', 4) then
            return
        end

        if privateAreaType ~= nil then
            fail(player, 'An instance reset does not take a private-area type.')
            return
        end

        local privateArea = player:getPrivateArea()
        if privateArea == nil then
            bahamut.gmCommands.error(player, 'instance', 'The caller is not inside content.')
            return
        end

        local entry = bahamut.instance.outcomes[privateArea.name]
        if entry == nil or not entry.canFail then
            bahamut.gmCommands.error(player, 'instance', string.format(
                "Content '%s' has no abort path.", privateArea.name))
            return
        end

        bahamut.gmCommands.requestAbort(player, 'instance', privateArea.name)
        return
    end

    if outcome == 'win' or outcome == 'fail' then
        if privateAreaType ~= nil then
            fail(player, 'An instance outcome does not take a private-area type.')
            return
        end

        local privateArea = player:getPrivateArea()
        if privateArea == nil then
            fail(player, 'The caller is not inside content.')
            return
        end

        local entry = bahamut.instance.outcomes[privateArea.name]
        if entry == nil then
            fail(player, string.format(
                "Content '%s' has no allowlisted GM outcome.", privateArea.name))
            return
        end

        if outcome == 'win' then
            if entry.winSignal == nil then
                fail(player, string.format(
                    "Content '%s' does not support a forced win.", privateArea.name))
                return
            end

            sendSignal(entry.winSignal)
            return
        end

        if not entry.canFail then
            fail(player, string.format(
                "Content '%s' does not support a forced failure.", privateArea.name))
            return
        end

        local zone = player:getZone()
        if zone == nil then
            fail(player, 'The caller has no active zone object.')
            return
        end

        zone:contentFailed()
        return
    end

    local entry = outcome and bahamut.instance.entries[outcome] or nil
    if entry ~= nil then
        if privateAreaType ~= nil then
            fail(player, 'A catalog entry does not take a private-area type.')
            return
        end

        if player:getContentGroupId() ~= 0 then
            fail(player, 'Leave the duty first.')
            return
        end

        if player:getQuest(entry.questId) ~= nil then
            fail(player, string.format(
                'Quest precondition failed: tutorial replay requires quest %d to be inactive.',
                entry.questId))
            return
        end

        local questActor = getStaticActorById(questActorPrefix + entry.questId)
        if questActor == nil then
            fail(player, string.format(
                'Quest precondition failed: quest actor %d is unavailable.', entry.questId))
            return
        end

        local zone = player:getZone()
        if zone == nil then
            fail(player, 'The caller has no active zone object.')
            return
        end

        player:addQuest(entry.questId, true)
        local quest = player:getQuest(entry.questId)
        if quest == nil then
            fail(player, string.format(
                'Quest precondition failed: temporary quest %d could not be created.',
                entry.questId))
            return
        end

        local definition = Quest.getByQuestId(entry.questId)
        if definition == nil then
            fail(player, string.format(
                'Quest precondition failed: no definition for quest %d.',
                entry.questId))
            return
        end

        -- The GM transition uses the immediate dispatch cause.
        definition:transition(player,
            {
                milestone = 'gm:instance',
                prog = { from = 0, to = entry.questPhase },
                journal = { phase = entry.questPhase },
                cause = 'immediate',
            })
        player:setCharVar(bahamut.instance.gmTutorialQuestVar, entry.questId)

        local contentArea = zone:createContentArea(
            player,
            contentAreaClassPath,
            entry.contentScript,
            entry.contentName,
            entry.directorPath,
            entry.zoneId)
        if contentArea == nil then
            fail(player, string.format(
                "Content precondition failed: '%s' could not be created.", outcome))
            return
        end

        local director = contentArea:getContentDirector()
        if director == nil then
            fail(player, string.format(
                "Director precondition failed: '%s' has no content director.", outcome))
            return
        end

        director:startDirector(false)
        player:kickEvent(director, 'noticeEvent', true)
        player:setLoginDirector(director)
        player:changeState(0)
        getWorldManager():changeZoneContent(
            player,
            contentArea,
            entry.position[1],
            entry.position[2],
            entry.position[3],
            entry.position[4],
            entry.spawnType)
        return
    end

    if privateAreaName == nil then
        fail(player, 'A catalog name, win, fail, cleanup, or a private-area name and type is required.')
        return
    end

    if privateAreaType == nil then
        fail(player, string.format(
            '"%s" is not a catalog name. To warp into a private area, give its type after the name.',
            privateAreaName))
        return
    end

    if #privateAreaName > privateAreaNameMaxLength
        or privateAreaName:match('^[%a][%w_]*$') == nil then
        fail(player, string.format(
            'Private-area name "%s" must be an identifier of at most 32 characters.', privateAreaName))
        return
    end

    if privateAreaType < 0 or privateAreaType > 255 then
        fail(player, string.format('Private-area type must be from 0 to 255 (got %.14g).', privateAreaType))
        return
    end

    -- Content areas are per-player instances owned by their starter; a
    -- name-addressed warp would land outside every instance.
    if privateAreaName:sub(1, 13) == 'SimpleContent' then
        fail(player, 'Content areas are per player. Use !instance <catalog-name> to start one.')
        return
    end

    if player:getContentGroupId() ~= 0 then
        fail(player, 'Leave the duty first.')
        return
    end

    getWorldManager():warpToPrivateArea(player, privateAreaName, privateAreaType)
end

return commandObject
