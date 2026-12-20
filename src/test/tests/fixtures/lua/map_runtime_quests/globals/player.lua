function onLogin(player)
    local questById = player:getQuest(110001)
    _G.QUEST_BY_ID_ACTOR_ID = questById ~= nil and questById.actorId or 0
    _G.QUEST_BY_ID_PHASE = questById ~= nil and questById:getPhase() or -1
    _G.QUEST_BY_ID_FLAG_3 = questById ~= nil and questById:getQuestFlag(3) and 1 or 0
    _G.QUEST_BY_ID_FLAG_31 = questById ~= nil and questById:getQuestFlag(31) and 1 or 0

    local questByName = player:getQuest('Man0l0')
    _G.QUEST_BY_NAME_ACTOR_ID = questByName ~= nil and questByName.actorId or 0
    _G.QUEST_BY_OTHER_CASE_WAS_NIL = player:getQuest('man0l0') == nil and 1 or 0

    local missingQuest = player:getQuest('missing')
    _G.QUEST_MISSING_WAS_NIL = missingQuest == nil and 1 or 0
    _G.QUEST_HAS_BY_NAME = player:hasQuest('Man0l0') and 1 or 0
    _G.QUEST_HAS_OTHER_CASE = player:hasQuest('MAN0L0') and 1 or 0
    _G.QUEST_HAS_MISSING = player:hasQuest('missing') and 1 or 0

    _G.QUEST_COMPLETED_KNOWN = player:hasCompletedQuest(110001) and 1 or 0
    _G.QUEST_COMPLETED_UNKNOWN = player:hasCompletedQuest(999999) and 1 or 0

    questById:setQuestFlag(3, true)
    questById:setQuestFlag(4, false)
    questById:nextPhase(12)
end

-- Quest lookup clears must record saved actions.
function onBeginLogin(player)
    player:getQuest(110001):clearQuestData()
    player:getQuest(110001):clearQuestFlags()
end
