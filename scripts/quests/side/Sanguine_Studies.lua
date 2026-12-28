-----------------------------------
-- Quest: Sanguine Studies
-- Quest ID: 110754
-- Quest Actor: Wld0u2
-- Wiki: https://bahamut.miraheze.org/wiki/Sanguine_Studies
-- Seq 0: Gather barbarous chokers from the Amalj'aa grunts
-- Seq 1: Report back to Papala
-----------------------------------

local quest = Quest:new(bahamut.quest.side.SANGUINE_STUDIES)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 2170,
        items = { { itemId = bahamut.item.BLOOD_CURRANT_TART, quantity = 12 } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

quest.OBJECTIVE_AMOUNT = 3

quest.phases =
{
    [0] = { markers = { bahamut.journalMarker.sanguineStudies.AMALJAA_GRUNTS } },
    [1] = { markers = { bahamut.journalMarker.sanguineStudies.PAPALA } },
}

quest.onAbandonQuest = function(player)
    local papala = getWorldManager():getActorInWorldByUniqueId('Papala')
    if papala ~= nil and quest.canAcceptQuest(player) then
        papala:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The chokers are the objective, so the last grunt transitions instead of
-- counting: the journal writes the full tally with the phase.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.AMALJAA_GRUNT then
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

local offerFromPapala = quest:acceptOffer('processEventPapalaStart', 'Wld0u2')

local completeAtPapala = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToPapala = quest:turnIn(completeAtPapala)

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.EASTERN_THANALAN] =
        {
            ['Papala'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = offerFromPapala,
            },
        },
    },
}

quest.sections =
{
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.EASTERN_THANALAN] =
        {
            ['Papala'] = quest:progressEvent('processEvent000'),
        },
    },

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.EASTERN_THANALAN] =
        {
            ['Papala'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToPapala,
            },
        },
    },
}

return quest
