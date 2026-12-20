-----------------------------------
-- Quest: A Forbidden Love
-- Quest ID: 110664
-- Quest Actor: Etc2g0
-- Wiki: https://bahamut.miraheze.org/wiki/A_Forbidden_Love
-- Seq 0: Cull mirror roselets for Ethelinda
-- Seq 1: Carry Ethelinda's word to Lonsygg
-- Seq 2: Bring Lonsygg's answer back to Ethelinda
-- Seq 3: Turned in
-----------------------------------

local quest = Quest:new(bahamut.quest.side.A_FORBIDDEN_LOVE)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 2661,
        items = { { itemId = bahamut.item.BRONZE_AZAGAI, quantity = 12 } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        player:hasCompletedQuest(bahamut.quest.side.EMBARRASSING_EXCERPTS) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 2
end

quest.OBJECTIVE_AMOUNT = 3

-- Abandoning hands the objective back to Ethelinda and takes Lonsygg's marker
-- away, since he only carries one while the errand is running.
quest.onAbandonQuest = function(player)
    local ethelinda = getWorldManager():getActorInWorldByUniqueId('Ethelinda')
    local lonsygg = getWorldManager():getActorInWorldByUniqueId('Lonsygg')
    if ethelinda ~= nil and quest.canAcceptQuest(player) then
        ethelinda:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if lonsygg ~= nil then
        lonsygg:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

-- The kill that fills the last slot completes the objective outright, so the
-- counter is projected to its target instead of being incremented again.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.MIRROR_ROSELET then
        if activeQuest:getCounter(0) >= quest.OBJECTIVE_AMOUNT - 1 then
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

local carryWordToEthelinda = quest:transition(
    {
        milestone = 'event:processEvent000',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local finishQuest = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 3 },
        journal = { phase = 3 },
    })

local acceptFromEthelinda = quest:acceptOffer('processEventEthelindaStart', 'Etc2g0')

-- Lonsygg keeps his marker until his answer is actually given, so the clear
-- rides on the transition applying rather than on the event finishing.
local function hearLonsyggOut(player, npc)
    if carryWordToEthelinda(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local turnInToEthelinda = quest:turnIn(finishQuest)

quest.offers =
{
    {
        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Ethelinda'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromEthelinda,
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

        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Ethelinda'] = quest:progressEvent('processEvent000_2'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Ethelinda'] = quest:progressEvent('processEvent000_2'),
        },

        [bahamut.zone.GRIDANIA] =
        {
            ['Lonsygg'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent000'),
            },

            onFinish =
            {
                ['processEvent000'] = hearLonsyggOut,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 2
        end,

        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Ethelinda'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent005'),
            },

            onFinish =
            {
                ['processEvent005'] = turnInToEthelinda,
            },
        },

        [bahamut.zone.GRIDANIA] =
        {
            ['Lonsygg'] = quest:progressEvent('processEvent005_2'),
        },
    },
}

return quest
