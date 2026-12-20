-----------------------------------
-- Quest: Revenge on the Reavers
-- Quest ID: 110636
-- Quest Actor: Etc1l3
-- Wiki: https://bahamut.miraheze.org/wiki/Revenge_on_the_Reavers
-- Seq 0: cull the reavers
-- Seq 1: report the cull back to Chaunollet
-- Seq 2: complete
-----------------------------------

local quest = Quest:new(bahamut.quest.side.REVENGE_ON_THE_REAVERS)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 5340,
        items = { { itemId = bahamut.item.FELT_TROUSERS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

-- OBJECTIVE_AMOUNT stays a quest field; the objective bnpc class id is
-- read directly off bahamut.bnpcClass at the kill hook call site.
quest.OBJECTIVE_AMOUNT = 8

quest.onAbandonQuest = function(player)
    local chaunollet = getWorldManager():getActorInWorldByUniqueId('Chaunollet')
    if chaunollet ~= nil and quest.canAcceptQuest(player) then
        chaunollet:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- Any of the three reaver kinds counts. The counter tops out one kill early:
-- the last reaver is the transition itself, which writes the full count into
-- the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and
        (bnpcClassId == bahamut.bnpcClass.SERPENT_REAVER_EYE or
            bnpcClassId == bahamut.bnpcClass.SERPENT_REAVER_FIN or
            bnpcClassId == bahamut.bnpcClass.SERPENT_REAVER_CLAW) then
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

local acceptFromChaunollet = quest:acceptOffer('processEventChaunolletStart', 'Etc1l3', quest.OBJECTIVE_AMOUNT)

-- Chaunollet retells the count from the static quest actor rather than the
-- owned quest, the way the offer named him.
local function retellTheCull(player)
    return quest:event('processEvent000Chaunollet', quest.OBJECTIVE_AMOUNT):actor(getStaticActor('Etc1l3'))
end

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToChaunollet = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Chaunollet'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromChaunollet,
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
            ['Chaunollet'] = { onTrigger = retellTheCull },
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Chaunollet'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010Chaunollet'),
            },

            onFinish =
            {
                ['processEvent010Chaunollet'] = turnInToChaunollet,
            },
        },
    },
}

return quest
