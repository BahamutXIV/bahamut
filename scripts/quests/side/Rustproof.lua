-----------------------------------
-- Quest: Rustproof
-- Quest ID: 110756
-- Quest Actor: Wld0u4
-- Wiki: https://bahamut.miraheze.org/wiki/Rustproof
-- Seq 0: Gather vials of stinky yellow liquid from the Amalj'aa drudges
-- Seq 1: Report back to Papala
-----------------------------------

local quest = Quest:new(bahamut.quest.side.RUSTPROOF)

quest.rewards =
{
    ['completion:event'] = { exp = 1980, gil = 13000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        player:hasCompletedQuest(bahamut.quest.side.SANGUINE_STUDIES) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

quest.OBJECTIVE_AMOUNT = 6

quest.phases =
{
    [0] = { markers = { bahamut.journalMarker.rustproof.AMALJAA_DRUDGES } },
    [1] = { markers = { bahamut.journalMarker.rustproof.PAPALA } },
}

quest.onAbandonQuest = function(player)
    local papala = getWorldManager():getActorInWorldByUniqueId('Papala')
    if papala ~= nil and quest.canAcceptQuest(player) then
        papala:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The vials are the objective, so the last drudge transitions instead of
-- counting: the journal writes the full tally with the phase.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.AMALJAA_DRUDGE then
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

local offerFromPapala = quest:acceptOffer('processEventPAPALAStart', 'Wld0u4', quest.OBJECTIVE_AMOUNT)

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
        priority = bahamut.questPriority.DEFAULT,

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
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.EASTERN_THANALAN] =
        {
            ['Papala'] = quest:progressEvent('processEvent_000_1', quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.EASTERN_THANALAN] =
        {
            ['Papala'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            onFinish =
            {
                ['processEvent_010'] = turnInToPapala,
            },
        },
    },
}

return quest
