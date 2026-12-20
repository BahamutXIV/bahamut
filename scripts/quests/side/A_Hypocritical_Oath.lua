-----------------------------------
-- Quest: A Hypocritical Oath
-- Quest ID: 110707
-- Quest Actor: Etc2i1
-- Wiki: https://bahamut.miraheze.org/wiki/A_Hypocritical_Oath
-- Seq 0: Cull antelope does for Arscelin
-- Seq 1: Report the cull to Arscelin
-- Seq 2: Quest complete
-----------------------------------

local quest = Quest:new(bahamut.quest.side.A_HYPOCRITICAL_OATH)

quest.rewards =
{
    ['completion:event'] = { exp = 1620, gil = 12500 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

quest.OBJECTIVE_AMOUNT = 5

quest.onAbandonQuest = function(player)
    local arscelin = getWorldManager():getActorInWorldByUniqueId('Arscelin')
    if arscelin ~= nil and quest.canAcceptQuest(player) then
        arscelin:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The kill that fills the last slot completes the objective outright, so the
-- counter is projected to its target instead of being incremented again.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.ANTELOPE_DOE then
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

local acceptFromArscelin = quest:acceptOffer('processEventArscelinStart', 'Etc2i1')

local turnInToArscelin = quest:turnIn(finishQuest)

quest.offers =
{
    {
        [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] =
        {
            ['Arscelin'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromArscelin,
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

        [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] =
        {
            ['Arscelin'] = quest:progressEvent('processEvent000'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] =
        {
            ['Arscelin'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToArscelin,
            },
        },
    },
}

return quest
