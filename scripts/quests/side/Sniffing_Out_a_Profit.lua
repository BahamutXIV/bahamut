-----------------------------------
-- Quest: Sniffing Out a Profit
-- Quest ID: 110774
-- Quest Actor: Wld0l4
-- Wiki: https://bahamut.miraheze.org/wiki/Sniffing_Out_a_Profit
-- Seq 0: Ask Faine about cargo prospects at Halfstone
-- Seq 1: Report the Althyk lavender back to Ahldskyf
-----------------------------------

local quest = Quest:new(bahamut.quest.side.SNIFFING_OUT_A_PROFIT)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 3100,
        items = { { itemId = bahamut.item.GRADE_4_DARK_MATTER, quantity = 2 } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.side.LETTING_OUT_ORIONS_BELT)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

quest.phases =
{
    [0] = { markers = { bahamut.journalMarker.sniffingOutAProfit.FAINE } },
    [1] = { markers = { bahamut.journalMarker.sniffingOutAProfit.AHLDSKYF } },
}

quest.onAbandonQuest = function(player)
    local ahldskyf = getWorldManager():getActorInWorldByUniqueId('Ahldskyf')
    if ahldskyf ~= nil and quest.canAcceptQuest(player) then
        ahldskyf:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    local faine = getWorldManager():getActorInWorldByUniqueId('Faine')
    if faine ~= nil then
        faine:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local acceptFromAhldskyf = quest:acceptOffer('processEventAhldskyffStart', 'Wld0l4')

local carryTaskToFaine = quest:transition(
    {
        milestone = 'handoff:event',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local function hearFaineOut(player, npc)
    if carryTaskToFaine(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local finishAtAhldskyf = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToAhldskyf = quest:turnIn(finishAtAhldskyf)

quest.offers =
{
    -- Ahldskyf still answers for Letting Out Orion's Belt until it is done.
    {
        priority = bahamut.questPriority.DEFAULT,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Ahldskyf'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromAhldskyf,
            },
        },
    },
}

quest.sections =
{
    -- Ahldskyf's own beats outrank Letting Out Orion's Belt's leftover routes.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Ahldskyf'] = quest:progressEvent('processEvent000'),
        },
    },

    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.WESTERN_LA_NOSCEA] =
        {
            ['Faine'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent005'),
            },

            onFinish =
            {
                ['processEvent005'] = hearFaineOut,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.WESTERN_LA_NOSCEA] =
        {
            ['Faine'] = quest:progressEvent('processEvent005_2'),
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Ahldskyf'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToAhldskyf,
            },
        },
    },
}

return quest
