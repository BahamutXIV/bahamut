-----------------------------------
-- Quest: Spores on the Brain
-- Quest ID: 110765
-- Quest Actor: Wld0g4
-- Wiki: https://bahamut.miraheze.org/wiki/Spores_on_the_Brain
-- Seq 0: Hunt mature funguars for their spore sacs
-- Seq 1: Return the spore sacs to Marcette
-----------------------------------

local quest = Quest:new(bahamut.quest.side.SPORES_ON_THE_BRAIN)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 500,
        gil = 5000,
        items = { { itemId = bahamut.item.COTTON_SCARF } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        player:hasCompletedQuest(bahamut.quest.side.IN_THE_NAME_OF_SCIENCE) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

quest.OBJECTIVE_AMOUNT = 8

quest.phases =
{
    [0] = { markers = { bahamut.journalMarker.sporesOnTheBrain.FUNGUAR_AREA } },
    [1] = { markers = { bahamut.journalMarker.sporesOnTheBrain.MARCETTE } },
}

quest.onAbandonQuest = function(player)
    local marcette = getWorldManager():getActorInWorldByUniqueId('Marcette')
    if marcette ~= nil and quest.canAcceptQuest(player) then
        marcette:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.MATURE_FUNGUAR then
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

local offerFromMarcette = quest:acceptOffer('processEventMarcetteStart', 'Wld0g4')

local turnInToMarcette = quest:turnIn(completeAtMarcette)

quest.offers =
{
    {
        -- This offer stays below In the Name of Science until it is done.
        priority = bahamut.questPriority.DEFAULT,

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
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Marcette'] = quest:progressEvent('processEvent000_2'),
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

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
