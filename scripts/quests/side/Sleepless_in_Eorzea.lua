-----------------------------------
-- Quest: Sleepless in Eorzea
-- Quest ID: 110676
-- Quest Actor: Etc1u1
-- Wiki: https://bahamut.miraheze.org/wiki/Sleepless_in_Eorzea
-- Seq 0: cull the nutgrabber marmots
-- Seq 1: report the cull back to Kukusi
-- Seq 2: complete
-----------------------------------

local quest = Quest:new(bahamut.quest.side.SLEEPLESS_IN_EORZEA)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 300,
        items = { { itemId = bahamut.item.COTTON_SHEPHERDS_TUNIC } },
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
quest.OBJECTIVE_AMOUNT = 8

quest.onAbandonQuest = function(player)
    local kukusi = getWorldManager():getActorInWorldByUniqueId('Kukusi')
    if kukusi ~= nil and quest.canAcceptQuest(player) then
        kukusi:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The counter tops out one kill early: the last marmot is the transition
-- itself, which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.NUTGRABBER_MARMOT then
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

local acceptFromKukusi = quest:acceptOffer('processEventKukusiStart', 'Etc1u1', 0, quest.OBJECTIVE_AMOUNT)

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToKukusi = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.ULDAH_209] =
        {
            ['Kukusi'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromKukusi,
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
            ['Kukusi'] = quest:progressEvent('processEvent000_3', 0, quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Kukusi'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent000_2', 1),
            },

            onFinish =
            {
                ['processEvent000_2'] = turnInToKukusi,
            },
        },
    },
}

return quest
