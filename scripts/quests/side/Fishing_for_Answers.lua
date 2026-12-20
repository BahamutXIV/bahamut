-----------------------------------
-- Quest: Fishing for Answers
-- Quest ID: 110643
-- Quest Actor: Etc2l0
-- Wiki: https://bahamut.miraheze.org/wiki/Fishing_for_Answers
-- Seq 0: Thin the giant crabs out
-- Seq 1: Report back to Robairlain
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.FISHING_FOR_ANSWERS)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 1891,
        items = { { itemId = bahamut.item.CRAB_BALL, quantity = 50 } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

local crabsWanted = 5

quest.onAbandonQuest = function(player)
    local robairlain = getWorldManager():getActorInWorldByUniqueId('Robairlain')
    if robairlain ~= nil and quest.canAcceptQuest(player) then
        robairlain:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.GIANT_CRAB then
        local nextCount = activeQuest:getCounter(0) + 1
        if nextCount >= crabsWanted then
            return quest:transition(player,
                {
                    milestone = 'objectives:complete',
                    prog = { from = 0, to = 1 },
                    journal =
                    {
                        phase = 1,
                        counters = { [0] = crabsWanted },
                    },
                    cause = 'immediate',
                })
        end

        activeQuest:incrementCounter(0, 1)
    end
end

local acceptFromRobairlain = quest:acceptOffer('processEventEadbertStart', 'Etc2l0')

local finishQuest = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToRobairlain = quest:turnIn(finishQuest)

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Robairlain'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromRobairlain,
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
            ['Robairlain'] = quest:progressEvent('processEvent000'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Robairlain'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent005'),
            },

            onFinish =
            {
                ['processEvent005'] = turnInToRobairlain,
            },
        },
    },
}

return quest
