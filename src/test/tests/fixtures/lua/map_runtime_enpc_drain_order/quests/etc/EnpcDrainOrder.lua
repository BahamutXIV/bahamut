-- Quest half of the ENpc drain-order probe: onStateChange derives the Yda
-- marker from the journal phase, so it reports whichever phase the framework
-- had saved by the time the re-derivation ran.

bahamut = bahamut or {}
bahamut.quest = bahamut.quest or {}
bahamut.quest._byQuestId = bahamut.quest._byQuestId or {}

local SEQ_START = 0
local SEQ_AFTER = 35

local YDA_CLASS_ID = 1001000

local quest = {}
quest.questId = 110001

quest.onStateChange = function(player, ownedQuest)
    local phase = ownedQuest:getPhase()
    ENPC_DRAIN_ORDER_DERIVED_PHASE = phase

    if phase == SEQ_AFTER then
        ownedQuest:setENpc(YDA_CLASS_ID, 1, true, false, false)
    elseif phase == SEQ_START then
        ownedQuest:setENpc(YDA_CLASS_ID, 3, true, false, false)
    end
end

-- Present so the counter-driven completion check runs a real nested hook whose
-- own settle would fire mid-batch if the batch-depth guard were removed.
quest.canCompleteQuest = function(player, ownedQuest)
    return false
end

bahamut.quest._byQuestId[110001] = quest
return quest
