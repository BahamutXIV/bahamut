-----------------------------------
-- Quest: Counting Sheep
-- Quest ID: 110706
-- Quest Actor: Etc2i0
-- Wiki: https://bahamut.miraheze.org/wiki/Counting_Sheep
-- Seq 0: Cull the dreadwolves
-- Seq 1: Report back to Patrick
-----------------------------------

local quest = Quest:new(bahamut.quest.side.COUNTING_SHEEP)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 1620,
        items = { { itemId = bahamut.item.GRILLED_DODO, quantity = 12 } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

quest.OBJECTIVE_AMOUNT = 4

quest.onAbandonQuest = function(player)
    local patrick = getWorldManager():getActorInWorldByUniqueId('Patrick')
    if patrick ~= nil and quest.canAcceptQuest(player) then
        patrick:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The kill counter is the objective, so the last dreadwolf transitions instead
-- of counting: the journal writes the full tally with the phase.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.DREADWOLF then
        if activeQuest:getCounter(0) >= quest.OBJECTIVE_AMOUNT - 1 then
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

local completeAtPatrick = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local offerFromPatrick = quest:acceptOffer('processEventPatrickStart', 'Etc2i0')

local turnInToPatrick = quest:turnIn(completeAtPatrick)

quest.offers =
{
    {
        [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] =
        {
            ['Patrick'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = offerFromPatrick,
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

        [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] =
        {
            ['Patrick'] = quest:progressEvent('processEvent000'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] =
        {
            ['Patrick'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToPatrick,
            },
        },
    },
}

return quest
