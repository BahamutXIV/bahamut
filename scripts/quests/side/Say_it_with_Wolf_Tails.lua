-----------------------------------
-- Quest: Say it with Wolf Tails
-- Quest ID: 110662
-- Quest Actor: Etc1g8
-- Wiki: https://bahamut.miraheze.org/wiki/Say_it_with_Wolf_Tails
-- Seq 0: cull the gnawing gnats
-- Seq 1: report the cull back to Francis
-- Seq 2: carry Francis's word to Imania in Limsa Lominsa
-- Seq 3: complete
-----------------------------------

local quest = Quest:new(bahamut.quest.side.SAY_IT_WITH_WOLF_TAILS)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 3040,
        items = { { itemId = bahamut.item.LINEN_COWL } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 2
end

-- OBJECTIVE_AMOUNT stays a quest field; the objective bnpc class id is read
-- directly off bahamut.bnpcClass at the kill hook call site. The wolf tail
-- is the journal's own reference id.
quest.OBJECTIVE_AMOUNT = 8

quest.onAbandonQuest = function(player)
    local francis = getWorldManager():getActorInWorldByUniqueId('Francis')
    local imania = getWorldManager():getActorInWorldByUniqueId('Imania')

    if francis ~= nil and quest.canAcceptQuest(player) then
        francis:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if imania ~= nil then
        imania:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

-- The counter tops out one kill early: the last gnat is the transition itself,
-- which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.GNAWING_GNAT then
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

local acceptFromFrancis = quest:acceptOffer('processEventFrancisStart1g8', 'Etc1g8', quest.OBJECTIVE_AMOUNT)

local advanceToImania = quest:transition(
    {
        milestone = 'phase:afterFrancis',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local function hearFrancisOut(player, npc)
    if advanceToImania(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 3 },
        journal = { phase = 3 },
    })

local turnInToImania = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Francis'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromFrancis,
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

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Francis'] = quest:progressEvent('processEventFrancisFree', 0, quest.OBJECTIVE_AMOUNT),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Francis'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventFrancisAfter', 0, quest.OBJECTIVE_AMOUNT),
            },

            onFinish =
            {
                ['processEventFrancisAfter'] = hearFrancisOut,
            },
        },
    },

    -- Carry the word to Imania and collect. Imania answers a higher-tier
    -- section of another quest, so these actions keep the declared tier instead
    -- of taking the active tier the literal would give them.
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 2
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Francis'] = quest:progressEvent('processEventFrancisAfterFree', 0, quest.OBJECTIVE_AMOUNT),
        },

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Imania'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventImania'),
            },

            onFinish =
            {
                ['processEventImania'] = turnInToImania,
            },
        },
    },
}

return quest
