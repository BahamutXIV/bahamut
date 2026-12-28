-----------------------------------
-- Quest: The Penultimate Prank
-- Quest ID: 110658
-- Quest Actor: Etc1g4
-- Wiki: https://bahamut.miraheze.org/wiki/The_Penultimate_Prank
-- Seq 0: Cull eight aurora anglers for Nicoliaux
-- Seq 1: Report the cull back to Nicoliaux
-- Seq 2: Turned in
-----------------------------------

local quest = Quest:new(bahamut.quest.side.THE_PENULTIMATE_PRANK)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 2661,
        items = { { itemId = bahamut.item.BOARSKIN_CRAKOWS } },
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

quest.phases =
{
    [0] = { markers = { bahamut.journalMarker.thePenultimatePrank.AURORA_ANGLERS } },
    [1] = {},
    [2] = {},
}

quest.onAbandonQuest = function(player)
    local nicoliaux = getWorldManager():getActorInWorldByUniqueId('Nicoliaux')
    if nicoliaux ~= nil and quest.canAcceptQuest(player) then
        nicoliaux:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The counter tops out one kill early: the eighth angler is the transition
-- itself, which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.AURORA_ANGLER then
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

-- The total (the fifth returned value) and the marker are captured at phase 0 with no progress
-- (xivl-captures:studies/quest-journal-map-wire/derived/evidence-map.md packets 75 and 96).
-- INFERRED: the total is the cull amount, the count comes first, and phase 1 keeps both.
quest.getJournalInformation = function(player, activeQuest)
    return activeQuest:getCounter(0), 0, 0, 0, quest.OBJECTIVE_AMOUNT
end

local acceptFromNicoliaux = quest:acceptOffer('processEventNicoliauxStart', 'Etc1g4', 0, quest.OBJECTIVE_AMOUNT)

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToNicoliaux = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.GRIDANIA] =
        {
            ['Nicoliaux'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromNicoliaux,
            },
        },
    },
}

-- Nicoliaux answers higher-tier sections of two other quests, so these sections
-- keep their declared tier instead of taking the active tier the literal would
-- otherwise give them.
quest.sections =
{
    {
        priority = bahamut.questPriority.OFFER,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Nicoliaux'] = quest:progressEvent('processEvent010', 0, quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        priority = bahamut.questPriority.OFFER,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Nicoliaux'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent020'),
            },

            onFinish =
            {
                ['processEvent020'] = turnInToNicoliaux,
            },
        },
    },
}

return quest
