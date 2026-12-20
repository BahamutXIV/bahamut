-----------------------------------
-- Quest: In the Name of Science
-- Quest ID: 110762
-- Quest Actor: Wld0g1
-- Wiki: https://bahamut.miraheze.org/wiki/In_the_Name_of_Science
-- Seq 0: Hunt sabletooth spriggans near the Tam-Tara Deepcroft
-- Seq 1: Return the sable teeth to Marcette
-----------------------------------

local quest = Quest:new(bahamut.quest.side.IN_THE_NAME_OF_SCIENCE)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 300,
        gil = 2500,
        items = { { itemId = bahamut.item.DODOSKIN_HARNESS } },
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

quest.phases =
{
    [0] = { markers = { bahamut.journalMarker.inTheNameOfScience.SPRIGGAN_AREA } },
    [1] = { markers = { bahamut.journalMarker.inTheNameOfScience.MARCETTE } },
}

quest.onAbandonQuest = function(player)
    local marcette = getWorldManager():getActorInWorldByUniqueId('Marcette')
    if marcette ~= nil and quest.canAcceptQuest(player) then
        marcette:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.SABLETOOTH_SPRIGGAN then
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

local completeAtMarcette = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local offerFromMarcette = quest:acceptOffer('processEventAtellouneStart', 'Wld0g1')

local turnInToMarcette = quest:turnIn(completeAtMarcette)

quest.offers =
{
    {
        -- Marcette also offers Spores on the Brain once this quest is done.
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Marcette'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = offerFromMarcette,
            },
        },
    },
}

quest.sections =
{
    -- Marcette's own beats stay below Spores on the Brain, which shares her.
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Marcette'] = quest:progressEvent('processEvent000_2'),
        },
    },

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Marcette'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToMarcette,
            },
        },
    },
}

return quest
