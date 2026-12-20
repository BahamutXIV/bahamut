-----------------------------------
-- Quest: A Knock in the Night
-- Quest ID: 110675
-- Quest Actor: Etc1u0
-- Wiki: https://bahamut.miraheze.org/wiki/A_Knock_in_the_Night
-- Seq 0: Gather cursed eyes for Eleanor
-- Seq 1: Return the eyes to Eleanor
-- Seq 2: Quest complete
-----------------------------------

local quest = Quest:new(bahamut.quest.side.A_KNOCK_IN_THE_NIGHT)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 3360,
        items = { { itemId = bahamut.item.PEARL_EARRINGS } },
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
    local eleanor = getWorldManager():getActorInWorldByUniqueId('Eleanor')
    if eleanor ~= nil and quest.canAcceptQuest(player) then
        eleanor:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The kill that fills the last slot completes the objective outright, so the
-- counter is projected to its target instead of being incremented again.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.CURSED_EYE then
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

local finishQuest = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

-- The opening event is told how many eyes the objective wants.
local acceptFromEleanor = quest:acceptOffer('processEventEleanorStart', 'Etc1u0', quest.OBJECTIVE_AMOUNT)

local turnInToEleanor = quest:turnIn(finishQuest)

quest.offers =
{
    {
        [bahamut.zone.ULDAH_209] =
        {
            ['Eleanor'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromEleanor,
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
            ['Eleanor'] = quest:progressEvent('processEvent000', quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Eleanor'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToEleanor,
            },
        },
    },
}

return quest
