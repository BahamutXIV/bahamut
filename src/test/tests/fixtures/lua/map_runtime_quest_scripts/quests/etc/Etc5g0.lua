bahamut = bahamut or {}
bahamut.quest = bahamut.quest or {}
bahamut.quest._byQuestId = bahamut.quest._byQuestId or {}

local quest = {}
quest.questId = 120005

quest.canCompleteQuest = function(player, ownedQuest)
    QUEST_HOOK_PLAYER_WAS_NIL = player == nil and 1 or 0
    QUEST_HOOK_ACTOR_ID = ownedQuest.actorId
    QUEST_HOOK_QUEST_ID = ownedQuest:getQuestId()
    QUEST_HOOK_PHASE = ownedQuest:getPhase()
    QUEST_HOOK_FLAG_3 = ownedQuest:getQuestFlag(3) and 1 or 0

    ownedQuest:setQuestFlag(4, true)
    ownedQuest:nextPhase(7)
    return true
end

quest.onAbandonQuest = function(player, ownedQuest)
    local Vkorolon = getWorldManager():getActorInWorldByUniqueId('Vkorolon')
    local Pfarahr = getWorldManager():getActorInWorldByUniqueId('Pfarahr')
    local missing = getWorldManager():getActorInWorldByUniqueId('Mestonnaux')

    if Vkorolon ~= nil then
        Vkorolon:setQuestGraphic(player, 0x2)
    end

    if Pfarahr ~= nil then
        Pfarahr:setQuestGraphic(player, 0x0)
    end

    QUEST_HOOK_MISSING_ACTOR_WAS_NIL = missing == nil and 1 or 0
end

bahamut.quest._byQuestId[120005] = quest
return quest
