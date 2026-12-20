-----------------------------------
-- Quest: An Inconvenient Dodo
-- Quest ID: 110680
-- Quest Actor: Etc1u5
-- Wiki: https://bahamut.miraheze.org/wiki/An_Inconvenient_Dodo
-- Seq 0: put down the stuffed dodos
-- Seq 1: report back to Ubokhn
-- Seq 2: complete
-----------------------------------

local quest = Quest:new(bahamut.quest.side.AN_INCONVENIENT_DODO)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 500,
        items = { { itemId = bahamut.item.BRASS_GORGET } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

-- OBJECTIVE_AMOUNT stays a quest field; the objective bnpc class id is
-- read directly off bahamut.bnpcClass at the kill hook call site.
quest.OBJECTIVE_AMOUNT = 8

quest.onAbandonQuest = function(player)
    local ubokhn = getWorldManager():getActorInWorldByUniqueId('Ubokhn')
    if ubokhn ~= nil and quest.canAcceptQuest(player) then
        ubokhn:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The counter tops out one kill early: the last dodo is the transition itself,
-- which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.STUFFED_DODO then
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

local acceptFromUbokhn = quest:acceptOffer('processEventUbokhnStart', 'Etc1u5', 0, quest.OBJECTIVE_AMOUNT)

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToUbokhn = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.ULDAH_209] =
        {
            ['Ubokhn'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromUbokhn,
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

        [bahamut.zone.ULDAH_209] =
        {
            ['Ubokhn'] = quest:progressEvent('processEventUbokhnAfterOffer', 5, quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Ubokhn'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010', 5),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToUbokhn,
            },
        },
    },
}

return quest
