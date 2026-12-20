-----------------------------------
-- Quest: Stone Deaf
-- Quest ID: 110666
-- Quest Actor: Etc2g2
-- Wiki: https://bahamut.miraheze.org/wiki/Stone_Deaf
-- Seq 0: cull the canopy galagos
-- Seq 1: report the cull back to Kinborow
-- Seq 2: complete
-----------------------------------

local quest = Quest:new(bahamut.quest.side.STONE_DEAF)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 1170,
        gil = 10000,
        items = { { itemId = bahamut.item.COTTON_ACTON } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

-- OBJECTIVE_AMOUNT stays a quest field; the objective bnpc class id is read
-- directly off bahamut.bnpcClass at the kill hook call site. The objective
-- item is the journal's own reference id.
quest.OBJECTIVE_AMOUNT = 5

quest.onAbandonQuest = function(player)
    local kinborow = getWorldManager():getActorInWorldByUniqueId('Kinborow')
    if kinborow ~= nil and quest.canAcceptQuest(player) then
        kinborow:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The counter tops out one kill early: the last galago is the transition
-- itself, which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.CANOPY_GALAGO then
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

-- Kinborow stands in both Gridania variants and offers the same actions in each,
-- so one accept and one turn-in serve both zone tables.
local acceptFromKinborow = quest:acceptOffer('processEventStart', 'Etc2g2')

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToKinborow = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.GRIDANIA] =
        {
            ['Kinborow'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromKinborow,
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

        [bahamut.zone.GRIDANIA] =
        {
            ['Kinborow'] = quest:progressEvent('processEventFree'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Kinborow'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventClear'),
            },

            onFinish =
            {
                ['processEventClear'] = turnInToKinborow,
            },
        },
    },
}

return quest
