-----------------------------------
-- Command: Login Event
-----------------------------------

local commandObject = {}

-- The client names the scene it played; the quest is added only if it is still offered.
local function accept(player, questId)
    local quest = questId and Quest.getByQuestId(questId)
    if quest ~= nil and quest.canAcceptQuest(player) then
        player:addQuest(questId)
    end
end

function commandObject.onEventStarted(player, actor, triggerName, dreamCode, innCode, narg1, narg2, bedActor)
    if dreamCode == 1 then
        local townQuests =
        {
            bahamut.quest.side.PRIVATE_EYES,
            bahamut.quest.side.IN_PLAIN_SIGHT,
            bahamut.quest.side.THE_USUAL_SUSPECT,
        }
        accept(player, townQuests[innCode])
        commandObject.warpOutOfInn(player, innCode)
    elseif dreamCode == 2 then
        accept(player, bahamut.quest.side.PROPHECY_INSPECTION)
        commandObject.warpOutOfInn(player, innCode)
    elseif dreamCode == 20 then
        commandObject.warpOutOfInn(player, innCode, true)
    end

    player:endEvent()
end

function commandObject.warpOutOfInn(player, innCode, isNightmare)
    local spawnCode = bahamut.spawn.NO_ANIM

    if isNightmare then
        spawnCode = bahamut.spawn.NIGHTMARE
    end

    if innCode == 1 then
        getWorldManager():changeZone(player, nil, 0, spawnCode, -444.266, 39.518, 191.000, 1.900, 133)
    elseif innCode == 2 then
        getWorldManager():changeZone(player, nil, 0, spawnCode, 59.252, 4.000, -1219.342, 0.852, 155)
    elseif innCode == 3 then
        getWorldManager():changeZone(player, nil, 0, spawnCode, -110.157, 202.000, 171.345, 0.000, 209)
    end
end

return commandObject
