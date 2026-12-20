-----------------------------------
-- Quest: Assessing the Damage
-- Quest ID: 110633
-- Quest Actor: Etc1l0
-- Wiki: https://bahamut.miraheze.org/wiki/Assessing_the_Damage
-- Seq 0: cull the jetsam jellies
-- Seq 1: report back to Haldberk
-- Seq 2: complete
-----------------------------------

local quest = Quest:new(bahamut.quest.side.ASSESSING_THE_DAMAGE)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 1440,
        items = { { itemId = bahamut.item.FINGERLESS_LEATHER_GLOVES } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

-- OBJECTIVE_AMOUNT stays a quest field; the objective bnpc class id is
-- read directly off bahamut.bnpcClass at the kill hook call site.
quest.OBJECTIVE_AMOUNT = 8

quest.onAbandonQuest = function(player)
    local haldberk = getWorldManager():getActorInWorldByUniqueId('Haldberk')
    if haldberk ~= nil and quest.canAcceptQuest(player) then
        haldberk:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The counter tops out one kill early: the last jelly is the transition itself,
-- which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.JETSAM_JELLY then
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

local acceptFromHaldberk = quest:acceptOffer('processEventHaldberkStart', 'Etc1l0', quest.OBJECTIVE_AMOUNT)

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToHaldberk = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Haldberk'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromHaldberk,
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
            ['Haldberk'] = quest:progressEvent('processEvent000', 0, quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Haldberk'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010', 2),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToHaldberk,
            },
        },
    },
}

return quest
