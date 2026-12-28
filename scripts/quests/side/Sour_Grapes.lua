-----------------------------------
-- Quest: Sour Grapes
-- Quest ID: 110773
-- Quest Actor: Wld0l3
-- Wiki: https://bahamut.miraheze.org/wiki/Sour_Grapes
-- Seq 0: Carry Syzfrusk's question to Lolojo
-- Seq 1: Report Lolojo's news back to Syzfrusk
-----------------------------------

local quest = Quest:new(bahamut.quest.side.SOUR_GRAPES)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 841,
        items = { { itemId = bahamut.item.LEATHER_POT_HELM } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

quest.phases =
{
    [0] = { markers = { bahamut.journalMarker.sourGrapes.LOLOJO } },
    [1] = { markers = { bahamut.journalMarker.sourGrapes.SYZFRUSK } },
}

quest.onAbandonQuest = function(player)
    local syzfrusk = getWorldManager():getActorInWorldByUniqueId('Q_Syzfrusk')
    if syzfrusk ~= nil and quest.canAcceptQuest(player) then
        syzfrusk:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    local lolojo = getWorldManager():getActorInWorldByUniqueId('Lolojo')
    if lolojo ~= nil then
        lolojo:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local acceptFromSyzfrusk = quest:acceptOffer('processEventOffersStart', 'Wld0l3')

local carryQuestionToLolojo = quest:transition(
    {
        milestone = 'handoff:event',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local function hearLolojoOut(player, npc)
    if carryQuestionToLolojo(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local finishAtSyzfrusk = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToSyzfrusk = quest:turnIn(finishAtSyzfrusk)

quest.offers =
{
    {
        [bahamut.zone.EASTERN_LA_NOSCEA] =
        {
            ['Q_Syzfrusk'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromSyzfrusk,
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

        [bahamut.zone.EASTERN_LA_NOSCEA] =
        {
            ['Q_Syzfrusk'] = quest:progressEvent('processEventFree'),

            ['Lolojo'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processlolojoEvent'),
            },

            onFinish =
            {
                ['processlolojoEvent'] = hearLolojoOut,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.EASTERN_LA_NOSCEA] =
        {
            ['Lolojo'] = quest:progressEvent('processlolojoEventFree'),

            ['Q_Syzfrusk'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventClear'),
            },

            onFinish =
            {
                ['processEventClear'] = turnInToSyzfrusk,
            },
        },
    },
}

return quest
