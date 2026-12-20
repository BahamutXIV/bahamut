-----------------------------------
-- func: skiptutorial
-- desc: Ends the caller's starting-city tutorial as if it had been played through: completes the opener, grants the next main scenario quest and moves the caller to its private start area.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = '',
}

-- The tutorial content area the opener runs in, from the instance catalog.
local function tutorialEntry(questId)
    for _, entry in pairs(bahamut.instance.entries) do
        if entry.questId == questId then
            return entry
        end
    end
end

function commandObject.onTrigger(player)
    local profile = bahamut.starterProfile.towns[player:getInitialTown()]
    if profile == nil then
        bahamut.gmCommands.error(player, 'skiptutorial', 'The caller has no starting city.')
        return
    end

    local openerId = profile.questId
    local openerLabel = bahamut.gmCommands.questLabel(openerId)
    if player:hasCompletedQuest(openerId) then
        bahamut.gmCommands.error(player, 'skiptutorial', string.format('%s is already completed.', openerLabel))
        return
    end

    if player:getQuest(openerId) == nil then
        bahamut.gmCommands.error(player, 'skiptutorial', string.format(
            '%s is not in the journal, so there is no tutorial to skip.', openerLabel))
        return
    end

    local handoff = Quest.getByQuestId(openerId).nextQuest
    local entry = tutorialEntry(openerId)
    local area = player:getPrivateArea()
    local inTutorialArea = area ~= nil and area.name == entry.contentName
    if player:getContentGroupId() ~= 0 and not inTutorialArea then
        bahamut.gmCommands.error(player, 'skiptutorial', 'Leave the duty first.')
        return
    end

    if bahamut.gmCommands.refuseUnreadyMove(player, 'skiptutorial') then
        return
    end

    -- Ends a tutorial event or kicked notice the client still holds open.
    player:endEvent()

    -- What bahamut.tutorial.runOpening sets: the scripted-loss HP floor, the
    -- weaponskill TP floor, the lesson widgets, and the fight's engaged state.
    player:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 0)
    player:setMod(bahamut.modifier.MINIMUM_TP_LOCK, 0)
    player:setHP(player:getMaxHP())

    bahamut.widgets.closeTutorial(player)
    bahamut.widgets.endTutorial(player)
    if player:isEngaged() then
        player:changeState(0)
    end

    -- The content area as each opener's onLeave closes it. The login recovery
    -- director belongs to the zone being left and goes with the move below.
    if inTutorialArea then
        player:getZone():contentFinished()
    end

    local gmMarker = bahamut.instance.gmTutorialQuestVar
    local markedQuestId = player:getCharVar(gmMarker)
    if markedQuestId == openerId then
        player:setCharVar(gmMarker, 0)
    end

    -- The hand-off Quest:beginNextQuest makes, without the start cutscene.
    player:completeQuest(openerId)
    player:clearVarsWithPrefix(Quest.getVarPrefix(openerId))
    local nextHeld = player:getQuest(handoff.nextQuestId) ~= nil
        or player:hasCompletedQuest(handoff.nextQuestId)
    if not nextHeld then
        player:addQuest(handoff.nextQuestId)
    end

    local nextActor = getStaticActor(handoff.nextActor)
    player:sendGameMessage(nextActor, handoff.nextQuestText.INSTANCE_INTRO, bahamut.messageType.SYSTEM)
    player:sendGameMessage(nextActor, handoff.nextQuestText.INSTANCE_EXIT_RULE, bahamut.messageType.SYSTEM)

    getWorldManager():changeZone(player, 'PrivateAreaMasterPast', handoff.warpIndex, bahamut.spawn.NO_ANIM,
        handoff.x, handoff.y, handoff.z, handoff.rot, handoff.zone)

    bahamut.gmCommands.info(player, 'skiptutorial', string.format(
        'Completed %s and %s %s. Moved to zone %d at (%.3f, %.3f, %.3f).',
        openerLabel, nextHeld and 'kept' or 'added', bahamut.gmCommands.questLabel(handoff.nextQuestId),
        handoff.zone, handoff.x, handoff.y, handoff.z))
end

return commandObject
