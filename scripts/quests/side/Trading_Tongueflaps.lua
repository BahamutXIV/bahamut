-----------------------------------
-- Quest: Trading Tongueflaps
-- Quest ID: 110771
-- Quest Actor: Wld0l1
-- Wiki: https://bahamut.miraheze.org/wiki/Trading_Tongueflaps
-- Seq 0: Carry Sweetnix's gossip to Ryssfloh
-- Seq 1: Report Ryssfloh's reply to Sweetnix
-----------------------------------

local quest = Quest:new(bahamut.quest.side.TRADING_TONGUEFLAPS)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 200,
        gil = 2500,
        items = { { itemId = bahamut.item.HEMPEN_ACTON } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

-- The spawn row names her in full; town scripts also answer to the short form.
quest.npcAliases = { SweetnixRosycheeks = { 'Sweetnix', 'Sweetnix_Rosycheeks' } }

quest.phases =
{
    [0] = { markers = { bahamut.journalMarker.tradingTongueflaps.RYSSFLOH } },
    [1] = { markers = { bahamut.journalMarker.tradingTongueflaps.SWEETNIX } },
}

quest.onAbandonQuest = function(player)
    local sweetnix = getWorldManager():getActorInWorldByUniqueId('Sweetnix_Rosycheeks')
    if sweetnix ~= nil and quest.canAcceptQuest(player) then
        sweetnix:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    local ryssfloh = getWorldManager():getActorInWorldByUniqueId('Ryssfloh')
    if ryssfloh ~= nil then
        ryssfloh:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local acceptFromSweetnix = quest:acceptOffer('processEventSweetnixStart', 'Wld0l1')

local carryGossipToRyssfloh = quest:transition(
    {
        milestone = 'handoff:event',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local function hearRyssflohOut(player, npc)
    if carryGossipToRyssfloh(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local finishAtSweetnix = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToSweetnix = quest:turnIn(finishAtSweetnix)

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Sweetnix_Rosycheeks'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromSweetnix,
            },

            ['Sweetnix'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromSweetnix,
            },
        },
    },
}

quest.sections =
{
    -- The reply stays below The Ink Thief's inkwell hand-over on the same NPC.
    {
        priority = bahamut.questPriority.FALLBACK,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            SweetnixRosycheeks = quest:progressEvent('followEvent005'),
        },
    },

    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LOWER_LA_NOSCEA] =
        {
            ['Ryssfloh'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = hearRyssflohOut,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LOWER_LA_NOSCEA] =
        {
            ['Ryssfloh'] = quest:progressEvent('followEvent015'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            SweetnixRosycheeks =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent020'),
            },

            onFinish =
            {
                ['processEvent020'] = turnInToSweetnix,
            },
        },
    },
}

return quest
