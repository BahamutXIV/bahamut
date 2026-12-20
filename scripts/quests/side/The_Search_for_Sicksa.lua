-----------------------------------
-- Quest: The Search for Sicksa
-- Quest ID: 110659
-- Quest Actor: Etc1g5
-- Wiki: https://bahamut.miraheze.org/wiki/The_Search_for_Sicksa
-- Seq 0: Cull eight bristletail marmots for Beli
-- Seq 1: Report the search back to Beli
-- Seq 2: Turned in
-----------------------------------

local quest = Quest:new(bahamut.quest.side.THE_SEARCH_FOR_SICKSA)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 300,
        items = { { itemId = bahamut.item.DODOSKIN_SUBLIGAR } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

quest.OBJECTIVE_AMOUNT = 8

quest.onAbandonQuest = function(player)
    local beli = getWorldManager():getActorInWorldByUniqueId('Beli')
    if beli ~= nil and quest.canAcceptQuest(player) then
        beli:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The counter tops out one kill early: the last marmot is the transition itself,
-- which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.BRISTLETAIL_MARMOT then
        local nextCount = activeQuest:getCounter(0) + 1
        if nextCount >= quest.OBJECTIVE_AMOUNT then
            return quest:transition(player,
                {
                    milestone = 'objectives:complete',
                    prog = { from = 0, to = 1 },
                    journal = { phase = 1, counters = { [0] = quest.OBJECTIVE_AMOUNT } },
                    cause = 'immediate',
                })
        end

        activeQuest:incrementCounter(0, 1)
    end
end

local acceptFromBeli = quest:acceptOffer('processEventLahonoStart', 'Etc1g5', 0, quest.OBJECTIVE_AMOUNT)

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToBeli = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Beli'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromBeli,
            },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Beli'] = quest:progressEvent('processEventFree', 0, quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Beli'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventAfter'),
            },

            onFinish =
            {
                ['processEventAfter'] = turnInToBeli,
            },
        },
    },
}

return quest
