-----------------------------------
-- Quest: Dressed to Be Killed
-- Quest ID: 110677
-- Quest Actor: Etc1u2
-- Wiki: https://bahamut.miraheze.org/wiki/Dressed_to_Be_Killed
-- Seq 0: Slay the dapper cadaver
-- Seq 1: Report back to Tutubuki
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.DRESSED_TO_BE_KILLED)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 5340,
        items = { { itemId = bahamut.item.WOOLEN_COWL } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

quest.onAbandonQuest = function(player)
    local tutubuki = getWorldManager():getActorInWorldByUniqueId('Tutubuki')
    if tutubuki ~= nil and quest.canAcceptQuest(player) then
        tutubuki:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The garb the cadaver wears; the objective is the kill, not the pickup.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.DAPPER_CADAVER then
        local nextCount = activeQuest:getCounter(0) + 1
        if nextCount >= 1 then
            return quest:transition(player,
                {
                    milestone = 'objectives:complete',
                    prog = { from = 0, to = 1 },
                    journal =
                    {
                        phase = 1,
                        counters = { [0] = 1 },
                    },
                    cause = 'immediate',
                })
        end

        activeQuest:incrementCounter(0, 1)
    end
end

local acceptFromTutubuki = quest:acceptOffer('processEventTutubukiStart', 'Etc1u2', 0, 1)

local finishQuest = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToTutubuki = quest:turnIn(finishQuest)

quest.offers =
{
    {
        [bahamut.zone.ULDAH_209] =
        {
            ['Tutubuki'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromTutubuki,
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
            ['Tutubuki'] = quest:progressEvent('processEvent000_2', 0, 1),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Tutubuki'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToTutubuki,
            },
        },
    },
}

return quest
