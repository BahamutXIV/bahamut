-----------------------------------
-- Quest: A Bitter Oil to Swallow
-- Quest ID: 110764
-- Quest Actor: Wld0g3
-- Wiki: https://bahamut.miraheze.org/wiki/A_Bitter_Oil_to_Swallow
-- Seq 0: Hunt oilbugs south of Buscarron's Fold
-- Seq 1: Return the scarlet oil to Eugenaire
-----------------------------------

local quest = Quest:new(bahamut.quest.side.A_BITTER_OIL_TO_SWALLOW)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 960,
        items = { { itemId = bahamut.item.COTTON_DOUBLET_VEST } },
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

quest.phases =
{
    [0] = { markers = { bahamut.journalMarker.aBitterOilToSwallow.OILBUG_AREA } },
    [1] = { markers = { bahamut.journalMarker.aBitterOilToSwallow.EUGENAIRE } },
}

quest.onAbandonQuest = function(player)
    local eugenaire = getWorldManager():getActorInWorldByUniqueId('Eugenaire')
    if eugenaire ~= nil and quest.canAcceptQuest(player) then
        eugenaire:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.OILBUG then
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

local completeAtEugenaire = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local offerFromEugenaire = quest:acceptOffer('processEventEugenaireStart', 'Wld0g3')

local turnInToEugenaire = quest:turnIn(completeAtEugenaire)

quest.offers =
{
    {
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Eugenaire'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = offerFromEugenaire,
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
            ['Eugenaire'] = quest:progressEvent('processEvent_000'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Eugenaire'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            onFinish =
            {
                ['processEvent_010'] = turnInToEugenaire,
            },
        },
    },
}

return quest
