-----------------------------------
-- Quest: Till Death Do Us Part
-- Quest ID: 110638
-- Quest Actor: Etc1l5
-- Wiki: https://bahamut.miraheze.org/wiki/Till_Death_Do_Us_Part
-- Seq 0: Cull eight musk roselings for Hlahono
-- Seq 1: Report the cull back to Hlahono
-- Seq 2: Turned in
-----------------------------------

local quest = Quest:new(bahamut.quest.side.TILL_DEATH_DO_US_PART)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 1440,
        items = { { itemId = bahamut.item.DODOSKIN_WRISTBANDS } },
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
-- directly off bahamut.bnpcClass at the kill hook call site. The decoded
-- objective item id sits with OBJECTIVE_AMOUNT.
quest.OBJECTIVE_AMOUNT = 8

quest.onAbandonQuest = function(player)
    local hlahono = getWorldManager():getActorInWorldByUniqueId('Hlahono')
    if hlahono ~= nil and quest.canAcceptQuest(player) then
        hlahono:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The counter tops out one kill early: the eighth roseling is the transition
-- itself, which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.MUSK_ROSELING then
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

local acceptFromHlahono = quest:acceptOffer('processEventLahonoStart', 'Etc1l5', 0, quest.OBJECTIVE_AMOUNT)

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToHlahono = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Hlahono'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromHlahono,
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
            ['Hlahono'] = quest:progressEvent('processEventFree', 0, quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Hlahono'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventAfter'),
            },

            onFinish =
            {
                ['processEventAfter'] = turnInToHlahono,
            },
        },
    },
}

return quest
