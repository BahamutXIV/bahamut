-----------------------------------
-- Quest: Ore for an Ore
-- Quest ID: 110687
-- Quest Actor: Etc2u2
-- Wiki: https://bahamut.miraheze.org/wiki/Ore_for_an_Ore
-- Seq 0: Put down the iron coblyns working the vein
-- Seq 1: Report back to Pahja Zhwan
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.ORE_FOR_AN_ORE)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 2970,
        items = { { itemId = bahamut.item.IRON_SLEDGEHAMMER } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

-- The ore the coblyns carry off; the objective counts kills, not pickups.
local coblynsWanted = 10

quest.onAbandonQuest = function(player)
    local pahjaZhwan = getWorldManager():getActorInWorldByUniqueId('Pahja_Zhwan')
    if pahjaZhwan ~= nil and quest.canAcceptQuest(player) then
        pahjaZhwan:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The counter tops out one kill early: the last coblyn is the transition
-- itself, which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.IRON_COBLYN then
        local nextCount = activeQuest:getCounter(0) + 1
        if nextCount >= coblynsWanted then
            return quest:transition(player,
                {
                    milestone = 'objectives:complete',
                    prog = { from = 0, to = 1 },
                    journal =
                    {
                        phase = 1,
                        counters = { [0] = coblynsWanted },
                    },
                    cause = 'immediate',
                })
        end

        activeQuest:incrementCounter(0, 1)
    end
end

-- Pahja Zhwan stands in both Ul'dah town copies and answers the same actions in
-- each, so the two zone tables share one accept and one turn-in.
local acceptFromPahjaZhwan = quest:acceptOffer('processEventPAHJAZHWANStart', 'Etc2u2')

local finishQuest = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToPahjaZhwan = quest:turnIn(finishQuest)

quest.offers =
{
    {
        [bahamut.zone.ULDAH] =
        {
            ['Pahja_Zhwan'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromPahjaZhwan,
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
            ['Pahja_Zhwan'] = quest:progressEvent('processEvent000'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Pahja_Zhwan'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToPahjaZhwan,
            },
        },
    },
}

return quest
