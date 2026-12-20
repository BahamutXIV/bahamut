-----------------------------------
-- Quest: Bridging the Gap
-- Quest ID: 110634
-- Quest Actor: Etc1l1
-- Wiki: https://bahamut.miraheze.org/wiki/Bridging_the_Gap
-- Seq 0: Cull the toll puks
-- Seq 1: Report back to Hihine
-----------------------------------

local quest = Quest:new(bahamut.quest.side.BRIDGING_THE_GAP)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 300,
        items = { { itemId = bahamut.item.COTTON_SCARF } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

quest.OBJECTIVE_AMOUNT = 8

quest.onAbandonQuest = function(player)
    local hihine = getWorldManager():getActorInWorldByUniqueId('Hihine')
    if hihine ~= nil and quest.canAcceptQuest(player) then
        hihine:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The kill counter is the objective, so the last puk transitions instead of
-- counting: the journal writes the full tally with the phase.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.TOLL_PUK then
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

local completeAtHihine = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local offerFromHihine = quest:acceptOffer('processEventHihineStart', 'Etc1l1', quest.OBJECTIVE_AMOUNT)

local turnInToHihine = quest:turnIn(completeAtHihine)

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Hihine'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = offerFromHihine,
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

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Hihine'] = quest:progressEvent('processEvent005_2', quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Hihine'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToHihine,
            },
        },
    },
}

return quest
