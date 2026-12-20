-----------------------------------
-- Quest: The Ultimate Prank
-- Quest ID: 110660
-- Quest Actor: Etc1g6
-- Wiki: https://bahamut.miraheze.org/wiki/The_Ultimate_Prank
-- Seq 0: Put Sylbyrt up to the prank
-- Seq 1: Cull three wandering wights
-- Seq 2: Report the cull to Sylbyrt
-- Seq 3: Report back to Nicoliaux
-- Seq 4: Turned in
-----------------------------------

local quest = Quest:new(bahamut.quest.side.THE_ULTIMATE_PRANK)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 3360,
        items = { { itemId = bahamut.item.LINEN_TROUSERS } },
    },
}

-- Nicoliaux only brings the second prank up once the first one landed.
quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        player:hasCompletedQuest(bahamut.quest.side.THE_PENULTIMATE_PRANK) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 3
end

-- OBJECTIVE_AMOUNT stays a quest field; the objective bnpc class id is read
-- directly off bahamut.bnpcClass at the kill hook call site. The decoded
-- objective item id sits with OBJECTIVE_AMOUNT.
quest.OBJECTIVE_AMOUNT = 3

quest.onAbandonQuest = function(player)
    local nicoliaux = getWorldManager():getActorInWorldByUniqueId('Nicoliaux')
    local sylbyrt = getWorldManager():getActorInWorldByUniqueId('Sylbyrt')
    if nicoliaux ~= nil and quest.canAcceptQuest(player) then
        nicoliaux:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if sylbyrt ~= nil then
        sylbyrt:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

-- The counter tops out one kill early: the third wight is the transition
-- itself, which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 1 and bnpcClassId == bahamut.bnpcClass.WANDERING_WIGHT then
        local nextCount = activeQuest:getCounter(0) + 1
        if nextCount >= quest.OBJECTIVE_AMOUNT then
            return quest:transition(player,
                {
                    milestone = 'objectives:complete',
                    prog = { from = 1, to = 2 },
                    journal = { phase = 2, counters = { [0] = quest.OBJECTIVE_AMOUNT } },
                    cause = 'immediate',
                })
        end

        activeQuest:incrementCounter(0, 1)
    end
end

local acceptFromNicoliaux = quest:acceptOffer('processEventNicoliauxStart', 'Etc1g6')

local advanceToWightCull = quest:transition(
    {
        milestone = 'phase:prank',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local advanceToReportBack = quest:transition(
    {
        milestone = 'phase:final',
        prog = { to = 3 },
        journal = { phase = 3 },
    })

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 4 },
        journal = { phase = 4 },
    })

local function takeUpTheCull(player, npc)
    if advanceToWightCull(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local function reportCullToSylbyrt(player, npc)
    if advanceToReportBack(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local turnInToNicoliaux = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        priority = bahamut.questPriority.DEFAULT,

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

quest.sections =
{
    -- Put Sylbyrt up to it; Nicoliaux only repeats himself. Nicoliaux answers
    -- higher-tier sections of two other quests, so the sections he appears in
    -- keep their declared tier instead of taking the active tier the literal
    -- would otherwise give them.
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Sylbyrt'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent000', 2, quest.OBJECTIVE_AMOUNT),
            },

            ['Nicoliaux'] = quest:progressEvent('followEvent000'),

            onFinish =
            {
                ['processEvent000'] = takeUpTheCull,
            },
        },

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Nicoliaux'] = quest:progressEvent('followEvent000'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Sylbyrt'] = quest:progressEvent('followEvent010', 2, quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        check = function(player, prog)
            return prog == 2
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Sylbyrt'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010', 2, quest.OBJECTIVE_AMOUNT),
            },

            onFinish =
            {
                ['processEvent010'] = reportCullToSylbyrt,
            },
        },
    },

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 3
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Nicoliaux'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent020'),
            },

            ['Sylbyrt'] = quest:progressEvent('followEvent020'),

            onFinish =
            {
                ['processEvent020'] = turnInToNicoliaux,
            },
        },

        [bahamut.zone.GRIDANIA_206] =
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
