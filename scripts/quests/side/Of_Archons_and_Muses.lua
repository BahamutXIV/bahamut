-----------------------------------
-- Quest: Of Archons and Muses
-- Quest ID: 110753
-- Quest Actor: Wld0u1
-- Wiki: https://bahamut.miraheze.org/wiki/Of_Archons_and_Muses
-- Seq 0: Gather material from Lyngwaek for the bard's tale
-- Seq 1: Report back to Tyago Moui
-----------------------------------

local quest = Quest:new(bahamut.quest.side.OF_ARCHONS_AND_MUSES)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 300,
        items = { { itemId = bahamut.item.DODOSKIN_WRISTGUARDS } },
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
    [0] = { markers = { bahamut.journalMarker.ofArchonsAndMuses.LYNGWAEK } },
    [1] = { markers = { bahamut.journalMarker.ofArchonsAndMuses.TYAGO_MOUI } },
}

quest.onAbandonQuest = function(player)
    local tyagoMoui = getWorldManager():getActorInWorldByUniqueId('Tyago_Moui')
    if tyagoMoui ~= nil and quest.canAcceptQuest(player) then
        tyagoMoui:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    local lyngwaek = getWorldManager():getActorInWorldByUniqueId('Lyngwaek')
    if lyngwaek ~= nil then
        lyngwaek:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local acceptFromTyagoMoui = quest:acceptOffer('processEventTyagomouiStart', 'Wld0u1')

local carryTaleToTyagoMoui = quest:transition(
    {
        milestone = 'handoff:event',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local function hearLyngwaekOut(player, npc)
    if carryTaleToTyagoMoui(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local finishAtTyagoMoui = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToTyagoMoui = quest:turnIn(finishAtTyagoMoui)

quest.offers =
{
    {
        [bahamut.zone.ULDAH_209] =
        {
            ['Tyago_Moui'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromTyagoMoui,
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
            ['Tyago_Moui'] = quest:progressEvent('followEvent005'),
        },
    },

    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Lyngwaek'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = hearLyngwaekOut,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Lyngwaek'] = quest:progressEvent('followEvent015'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Tyago_Moui'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent020'),
            },

            onFinish =
            {
                ['processEvent020'] = turnInToTyagoMoui,
            },
        },
    },
}

return quest
