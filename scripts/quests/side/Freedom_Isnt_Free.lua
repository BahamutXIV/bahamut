-----------------------------------
-- Quest: Freedom Isn't Free
-- Quest ID: 110686
-- Quest Actor: Etc2u1
-- Wiki: https://bahamut.miraheze.org/wiki/Freedom_Isn't_Free
-- Seq 0: Cut down the Amalj'aa strikers
-- Seq 1: Report back to Halstein
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.FREEDOM_ISNT_FREE)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 2820,
        items = { { itemId = bahamut.item.CRABSHELL_HORA } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

-- The ledger the strikers carry; the objective counts kills, not pickups.
local strikersWanted = 6

quest.onAbandonQuest = function(player)
    local halstein = getWorldManager():getActorInWorldByUniqueId('Halstein')
    if halstein ~= nil and quest.canAcceptQuest(player) then
        halstein:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.AMALJAA_STRIKER then
        local nextCount = activeQuest:getCounter(0) + 1
        if nextCount >= strikersWanted then
            return quest:transition(player,
                {
                    milestone = 'objectives:complete',
                    prog = { from = 0, to = 1 },
                    journal =
                    {
                        phase = 1,
                        counters = { [0] = strikersWanted },
                    },
                    cause = 'immediate',
                })
        end

        activeQuest:incrementCounter(0, 1)
    end
end

local acceptFromHalstein = quest:acceptOffer('processEventStart', 'Etc2u1')

local finishQuest = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToHalstein = quest:turnIn(finishQuest)

quest.offers =
{
    {
        [bahamut.zone.ULDAH] =
        {
            ['Halstein'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromHalstein,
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

        [bahamut.zone.ULDAH] =
        {
            ['Halstein'] = quest:progressEvent('processEventFree'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Halstein'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventClear'),
            },

            onFinish =
            {
                ['processEventClear'] = turnInToHalstein,
            },
        },
    },
}

return quest
