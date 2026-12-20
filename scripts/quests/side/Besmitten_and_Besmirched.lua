-----------------------------------
-- Quest: Besmitten and Besmirched
-- Quest ID: 110681
-- Quest Actor: Etc1u6
-- Wiki: https://bahamut.miraheze.org/wiki/Besmitten_and_Besmirched
-- Seq 0: Cull the moiling moles
-- Seq 1: Report back to Mohtfryd
-----------------------------------

local quest = Quest:new(bahamut.quest.side.BESMITTEN_AND_BESMIRCHED)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 500,
        items = { { itemId = bahamut.item.COTTON_TABARD } },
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
    local mohtfryd = getWorldManager():getActorInWorldByUniqueId('Mohtfryd')
    if mohtfryd ~= nil and quest.canAcceptQuest(player) then
        mohtfryd:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The kill counter is the objective, so the last mole transitions instead of
-- counting: the journal writes the full tally with the phase.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.MOILING_MOLE then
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

local completeAtMohtfryd = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local offerFromMohtfryd = quest:acceptOffer('processEventMohtfrydStart', 'Etc1u6', 0, quest.OBJECTIVE_AMOUNT)

local turnInToMohtfryd = quest:turnIn(completeAtMohtfryd)

quest.offers =
{
    {
        [bahamut.zone.ULDAH_209] =
        {
            ['Mohtfryd'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = offerFromMohtfryd,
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
            ['Mohtfryd'] = quest:progressEvent('processEventFree', 0, quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Mohtfryd'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventAfter', 0),
            },

            onFinish =
            {
                ['processEventAfter'] = turnInToMohtfryd,
            },
        },
    },
}

return quest
