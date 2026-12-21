bahamut = bahamut or {}
bahamut.quest = bahamut.quest or {}
bahamut.quest._byQuestId = bahamut.quest._byQuestId or {}

local quest = {}
quest.questId = 120003

quest.FLAG_TALKED_MESTONNAUX = 0
quest.FLAG_TALKED_SYBELL = 1
quest.FLAG_TALKED_NELLAURE = 2
quest.FLAG_TALKED_KHUMA_MOSHROCA = 4
quest.FLAG_TALKED_LEFWYNE = 8

quest.checkNextPhase = function(player)
    local ownedQuest = player:getQuest(120003)
    if ownedQuest ~= nil and
        ownedQuest:getQuestFlag(quest.FLAG_TALKED_MESTONNAUX) == true and
        ownedQuest:getQuestFlag(quest.FLAG_TALKED_SYBELL) == true and
        ownedQuest:getQuestFlag(quest.FLAG_TALKED_NELLAURE) == true and
        ownedQuest:getQuestFlag(quest.FLAG_TALKED_KHUMA_MOSHROCA) == true and
        ownedQuest:getQuestFlag(quest.FLAG_TALKED_LEFWYNE) == true
    then
        ownedQuest:nextPhase(243)
    end
end

quest.canCompleteQuest = function(player, ownedQuest)
    return ownedQuest:getPhase() == 243
end

quest.exerciseCounters = function(player, ownedQuest)
    QUEST_COUNTER_INITIAL_0 = ownedQuest:getCounter(0)
    QUEST_COUNTER_INITIAL_1 = ownedQuest:getCounter(1)
    QUEST_COUNTER_INITIAL_2 = ownedQuest:getCounter(2)
    ownedQuest:incrementCounter(0, 1)
    ownedQuest:incrementCounter(1, 3)
    ownedQuest:setCounter(2, 42)
end

-- Counter and flag writes must be visible to later reads in the same hook.
local function flagMask(ownedQuest)
    local mask = 0
    for bit = 0, 31 do
        if ownedQuest:getQuestFlag(bit) then
            mask = mask + 2 ^ bit
        end
    end

    return mask
end

quest.exerciseSameHookVisibility = function(player, ownedQuest)
    ownedQuest:incrementCounter(0, 5)
    SAME_HOOK_COUNTER0_AFTER_INC = ownedQuest:getCounter(0)
    ownedQuest:setCounter(1, 9)
    SAME_HOOK_COUNTER1_AFTER_SET = ownedQuest:getCounter(1)
    ownedQuest:setQuestFlag(3, true)
    SAME_HOOK_FLAG3_AFTER_SET = ownedQuest:getQuestFlag(3) and 1 or 0
    SAME_HOOK_FLAGS_AFTER_SET = flagMask(ownedQuest)
    ownedQuest:clearQuestData()
    SAME_HOOK_COUNTER0_AFTER_CLEAR = ownedQuest:getCounter(0)
    SAME_HOOK_FLAGS_AFTER_CLEAR = flagMask(ownedQuest)
end

bahamut.quest._byQuestId[120003] = quest
return quest
