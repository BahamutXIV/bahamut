-----------------------------------
-- Quest: The Usual Suspect
-- Quest ID: 110849
-- Quest Actor: Etc5u1
-- Wiki: https://bahamut.miraheze.org/wiki/The_Usual_Suspect
-- Seq 0: Take the wanted notice to Gauwyn the Gannet
-- Seq 1: Report the lead back to Otopa Pottopa
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.THE_USUAL_SUSPECT)

quest.rewards =
{
    ['completion:event'] = { exp = 500 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        (player:hasCompletedQuest(bahamut.quest.side.WASTE_NOT_WANT_NOT) or
            player:hasCompletedQuest(bahamut.quest.side.THE_INK_THIEF) or
            player:hasCompletedQuest(bahamut.quest.side.RING_OF_DECEIT))
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end


quest.onAbandonQuest = function(player)
    local otopaPottopa = getWorldManager():getActorInWorldByUniqueId('Otopa_Pottopa')
    local gauwynTheGannet = getWorldManager():getActorInWorldByUniqueId('Gauwyn_The_Gannet')

    if otopaPottopa ~= nil and quest.canAcceptQuest(player) then
        otopaPottopa:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if gauwynTheGannet ~= nil then
        gauwynTheGannet:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local function acceptFromOtopaPottopa(player, npc)
    -- A player who kept the notice from an earlier investigation opens on the
    -- shorter variant of the briefing.
    local hadNotice = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):hasItem(bahamut.item.WANTED_GAUWYN_THE_GANNET)
    local startEvent = hadNotice and 'processEventOTOPAPOTTOPAStart_2' or 'processEventOTOPAPOTTOPAStart'
    return quest:sequence(
        quest:event(startEvent):actor(getStaticActor('Etc5u1')):expect(1),
        quest:lambda(function(acceptingPlayer)
            if acceptingPlayer:addQuest(bahamut.quest.side.THE_USUAL_SUSPECT) == false then
                return true
            end

            bahamut.questItems.giveNotice(acceptingPlayer, bahamut.item.WANTED_GAUWYN_THE_GANNET)
            acceptingPlayer:sendGameMessage(getWorldMaster(), bahamut.gameMessage.LOG_OUT_WITH_ITEM, bahamut.messageType.SYSTEM, bahamut.item.WANTED_GAUWYN_THE_GANNET, 3071)
            npc:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
            return true
        end))
end

local followTheLead = quest:transition(
    {
        milestone = 'phase:clue',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local function takeGauwynsLead(player, npc)
    if followTheLead(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

-- The entrance warps straight in; retail asks no join confirm here.
local function enterTheInvestigation(player)
    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 11, -206.712, 195.148, 151.064, 1.821)
end

local function turnInToOtopaPottopa(player, npc)
    if advanceToCompletion(player) == 'applied' then
        player:completeQuest(bahamut.quest.side.THE_USUAL_SUSPECT)
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.LOG_OUT_WITH_ITEM, bahamut.messageType.SYSTEM, bahamut.item.WANTED_GAUWYN_THE_GANNET, 2075)
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

quest.offers =
{
    {
        priority = bahamut.questPriority.FALLBACK,

        [bahamut.zone.ULDAH] =
        {
            ['Otopa_Pottopa'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromOtopaPottopa,
            },
        },
    },

    -- The bed carries the visible offer marker even though it has no quest
    -- dialog. Keeping the marker in the quest offer registry lets the zone
    -- script remain a neutral event fallback.
    {
        priority = bahamut.questPriority.FALLBACK,

        [bahamut.zone.ULDAH] =
        {
            ['Hourglass_Bed'] =
            {
                onSpawnGraphic = 5,
                onTrigger = quest:noAction(),
            },
        },
    },
}

-- Every NPC here also answers higher-tier routes from the neighbouring Ul'dah
-- investigations, so the hunt sits at the fallback tier throughout.
quest.sections =
{
    {
        priority = bahamut.questPriority.FALLBACK,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Otopa_Pottopa'] = quest:progressEvent('processEvent_000_1'),

            ['Gauwyn_The_Gannet'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            ['Hildibrand'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010_1'),
            },

            ['Nashu_Mhakaracca'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010_2'),
            },

            ['Private_Area_Entrance_Etc5u1'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = enterTheInvestigation,
            },

            onFinish =
            {
                ['processEvent_010'] = takeGauwynsLead,
            },
        },

        [bahamut.zone.ULDAH_209] =
        {
            ['Gauwyn_The_Gannet'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            ['Hildibrand'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010_1'),
            },

            ['Nashu_Mhakaracca'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010_2'),
            },

            ['Private_Area_Entrance_Etc5u1'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = enterTheInvestigation,
            },

            onFinish =
            {
                ['processEvent_010'] = takeGauwynsLead,
            },
        },
    },

    {
        priority = bahamut.questPriority.FALLBACK,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Otopa_Pottopa'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent_020'),
            },

            ['Gauwyn_The_Gannet'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010_3'),
            },

            ['Hildibrand'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010_1'),
            },

            ['Nashu_Mhakaracca'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010_2'),
            },

            onFinish =
            {
                ['processEvent_020'] = turnInToOtopaPottopa,
            },
        },

        [bahamut.zone.ULDAH_209] =
        {
            ['Gauwyn_The_Gannet'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010_3'),
            },

            ['Hildibrand'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010_1'),
            },

            ['Nashu_Mhakaracca'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010_2'),
            },
        },
    },
}

return quest
