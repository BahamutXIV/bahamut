-----------------------------------
-- Quest: Embarrassing Excerpts
-- Quest ID: 110663
-- Quest Actor: Etc1g9
-- Wiki: https://bahamut.miraheze.org/wiki/Embarrassing_Excerpts
-- Seq 0: Recover the journal scraps from the opo-opos
-- Seq 1: Return the scraps to Lonsygg
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.EMBARRASSING_EXCERPTS)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 2661,
        crystals = { { itemId = bahamut.item.LIGHTNING_CRYSTAL, quantity = 20 } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

-- The scraps the opo-opos carry; the objective counts kills, not pickups.
local scrapsWanted = 5

quest.onAbandonQuest = function(player)
    local lonsygg = getWorldManager():getActorInWorldByUniqueId('Lonsygg')
    if lonsygg ~= nil and quest.canAcceptQuest(player) then
        lonsygg:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.OPO_OPO then
        local nextCount = activeQuest:getCounter(0) + 1
        if nextCount >= scrapsWanted then
            return quest:transition(player,
                {
                    milestone = 'objectives:complete',
                    prog = { from = 0, to = 1 },
                    journal =
                    {
                        phase = 1,
                        counters = { [0] = scrapsWanted },
                    },
                    cause = 'immediate',
                })
        end

        activeQuest:incrementCounter(0, 1)
    end
end

local acceptFromLonsygg = quest:acceptOffer('processEventLonsyggStart', 'Etc1g9')

local finishQuest = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToLonsygg = quest:turnIn(finishQuest)

quest.offers =
{
    {
        [bahamut.zone.GRIDANIA] =
        {
            ['Lonsygg'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromLonsygg,
            },
        },
    },
}

-- A Forbidden Love claims Lonsygg at the active tier, so these sections stay
-- one tier below it and lose to it while both quests are open.
quest.sections =
{
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Lonsygg'] = quest:progressEvent('processEvent005_2'),
        },
    },

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Lonsygg'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToLonsygg,
            },
        },
    },
}

return quest
