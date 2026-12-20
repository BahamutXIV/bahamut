-----------------------------------
-- Quest: Last Respects
-- Quest ID: 110665
-- Quest Actor: Etc2g1
-- Wiki: https://bahamut.miraheze.org/wiki/Last_Respects
-- Seq 0: Put down the lemurs disturbing the graves
-- Seq 1: Report back to Eadbert
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.LAST_RESPECTS)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 4260,
        crystals = { { itemId = bahamut.item.EARTH_CRYSTAL, quantity = 20 } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

-- The grave token the lemurs scatter; the objective counts kills, not pickups.
local lemursWanted = 4

quest.onAbandonQuest = function(player)
    local eadbert = getWorldManager():getActorInWorldByUniqueId('Eadbert')
    if eadbert ~= nil and quest.canAcceptQuest(player) then
        eadbert:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The counter tops out one kill early: the last lemur is the transition itself,
-- which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.LEMUR then
        local nextCount = activeQuest:getCounter(0) + 1
        if nextCount >= lemursWanted then
            return quest:transition(player,
                {
                    milestone = 'objectives:complete',
                    prog = { from = 0, to = 1 },
                    journal =
                    {
                        phase = 1,
                        counters = { [0] = lemursWanted },
                    },
                    cause = 'immediate',
                })
        end

        activeQuest:incrementCounter(0, 1)
    end
end

local acceptFromEadbert = quest:acceptOffer('processEventEadbertStart', 'Etc2g1')

local finishQuest = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToEadbert = quest:turnIn(finishQuest)

quest.offers =
{
    {
        [bahamut.zone.NORTH_SHROUD] =
        {
            ['Eadbert'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromEadbert,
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

        [bahamut.zone.NORTH_SHROUD] =
        {
            ['Eadbert'] = quest:progressEvent('processEvent000'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.NORTH_SHROUD] =
        {
            ['Eadbert'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent005'),
            },

            onFinish =
            {
                ['processEvent005'] = turnInToEadbert,
            },
        },
    },
}

return quest
