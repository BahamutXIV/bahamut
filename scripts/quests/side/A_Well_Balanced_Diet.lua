-----------------------------------
-- Quest: A Well-Balanced Diet
-- Quest ID: 110656
-- Quest Actor: Etc1g2
-- Wiki: https://bahamut.miraheze.org/wiki/A_Well-Balanced_Diet
-- Seq 0: hear Mestonnaux out at the Bannock
-- Seq 1: thin the popoto opto crop
-- Seq 2: report back to V'nabyano
-- Seq 3: complete
-----------------------------------

local quest = Quest:new(bahamut.quest.side.A_WELL_BALANCED_DIET)

quest.flags = { TalkedMestonnaux = 0 }

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 1891,
        items = { { itemId = bahamut.item.VELVETEEN_ROPE_BELT } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 2
end

-- OBJECTIVE_AMOUNT stays a quest field; the objective bnpc class id is
-- read directly off bahamut.bnpcClass at the kill hook call site.
quest.OBJECTIVE_AMOUNT = 8

quest.onAbandonQuest = function(player)
    local vnabyano = getWorldManager():getActorInWorldByUniqueId('Vnabyano')
    local mestonnaux = getWorldManager():getActorInWorldByUniqueId('Mestonnaux')

    if vnabyano ~= nil and quest.canAcceptQuest(player) then
        vnabyano:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if mestonnaux ~= nil then
        mestonnaux:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

-- The counter tops out one kill early: the last popoto opto is the transition
-- itself, which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 1 and bnpcClassId == bahamut.bnpcClass.POPOTO_OPOTO then
        if activeQuest:getCounter(0) >= quest.OBJECTIVE_AMOUNT - 1 then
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

local acceptFromVnabyano = quest:acceptOffer('processEventV_NabyanoStart', 'Etc1g2', 1, quest.OBJECTIVE_AMOUNT)

local advanceToTheCull = quest:transition(
    {
        milestone = 'event:processEvent00',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

-- Mestonnaux names the crop only once; the flag holds that against a replayed
-- talk that reaches the handler before the journal has moved.
local function hearMestonnauxOut(player, npc)
    if quest:getFlag(player, 'TalkedMestonnaux') then
        return
    end

    if advanceToTheCull(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
        quest:setFlag(player, 'TalkedMestonnaux', true)
    end
end

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 3 },
        journal = { phase = 3 },
    })

local turnInToVnabyano = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Vnabyano'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromVnabyano,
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
            ['Vnabyano'] = quest:progressEvent('processEventV_NabyanoStart00'),

            ['Mestonnaux'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent00', 0),
            },

            onFinish =
            {
                ['processEvent00'] = hearMestonnauxOut,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Vnabyano'] = quest:progressEvent('processEvent005_1'),
        },
    },

    {
        check = function(player, prog)
            return prog == 2
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Vnabyano'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent05_3'),
            },

            onFinish =
            {
                ['processEvent05_3'] = turnInToVnabyano,
            },
        },
    },
}

return quest
