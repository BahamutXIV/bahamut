-----------------------------------
-- Quest: Beryl Overboard
-- Quest ID: 110639
-- Quest Actor: Etc1l6
-- Wiki: https://bahamut.miraheze.org/wiki/Beryl_Overboard
-- Seq 0: gather the beryl the crabs swallowed
-- Seq 1: report back to Nanapiri
-- Seq 2: complete
-----------------------------------

local quest = Quest:new(bahamut.quest.side.BERYL_OVERBOARD)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 1440,
        items = { { itemId = bahamut.item.TARRED_VELVETEEN_LONGSASH } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        player:hasCompletedQuest(bahamut.quest.side.TILL_DEATH_DO_US_PART) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

-- OBJECTIVE_AMOUNT stays a quest field; the objective bnpc class id is
-- read directly off bahamut.bnpcClass at the kill hook call site.
quest.OBJECTIVE_AMOUNT = 8

quest.onAbandonQuest = function(player)
    local nanapiri = getWorldManager():getActorInWorldByUniqueId('Nanapiri')
    if nanapiri ~= nil and quest.canAcceptQuest(player) then
        nanapiri:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The counter tops out one kill early: the last crab is the transition itself,
-- which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.BERYL_CRAB then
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

local acceptFromNanapiri = quest:acceptOffer('processEventNanapiriStart', 'Etc1l6', quest.OBJECTIVE_AMOUNT)

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToNanapiri = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Nanapiri'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromNanapiri,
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
            ['Nanapiri'] = quest:progressEvent('processEvent005_2', quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Nanapiri'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToNanapiri,
            },
        },
    },
}

return quest
