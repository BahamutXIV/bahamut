-----------------------------------
-- Quest: In Plain Sight
-- Quest ID: 110829
-- Quest Actor: Etc5g1
-- Wiki: https://bahamut.miraheze.org/wiki/In_Plain_Sight
-- Seq 0: Rest at the Roost with the wanted poster in hand
-- Seq 10: Report the dream to Vkorolon
-- Seq 11: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.IN_PLAIN_SIGHT)

quest.rewards =
{
    ['completion:event'] = { exp = 500 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.side.THE_USUAL_SUSPECT)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 10
end

quest.onAbandonQuest = function(player)
    local otopaPottopa = getWorldManager():getActorInWorldByUniqueId('Otopa_Pottopa')
    if otopaPottopa ~= nil and quest.canAcceptQuest(player) then
        otopaPottopa:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    local vkorolon = getWorldManager():getActorInWorldByUniqueId('Vkorolon')
    if vkorolon ~= nil then
        vkorolon:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end

    local nicoliaux = getWorldManager():getActorInWorldByUniqueId('Nicoliaux')
    if nicoliaux ~= nil then
        nicoliaux:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

-- Message 51148: "Log out in The Roost (2075) with the Wanted poster...".
local function pointToTheRoost(player)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.LOG_OUT_WITH_ITEM, bahamut.messageType.SYSTEM, bahamut.item.WANTED_GAUWYN_THE_GANNET, 2075)
end

-- The opening event depends on whether the poster is already in hand, so the
-- offer picks its event name before the sequence starts.
local function acceptFromOtopaPottopa(player, npc)
    local hadPoster = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):hasItem(bahamut.item.WANTED_GAUWYN_THE_GANNET)
    local startEvent = hadPoster and 'processEventOTOPAPOTTOPAStart_2' or 'processEventOTOPAPOTTOPAStart'
    return quest:sequence(
        quest:event(startEvent):actor(getStaticActor('Etc5g1')):expect(1),
        quest:lambda(function(acceptingPlayer)
            if acceptingPlayer:addQuest(bahamut.quest.side.IN_PLAIN_SIGHT) == false then
                return true
            end

            bahamut.questItems.giveNotice(acceptingPlayer, bahamut.item.WANTED_GAUWYN_THE_GANNET)
            npc:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
            pointToTheRoost(acceptingPlayer)
            return true
        end))
end

local wakeFromTheDream = quest:transition(
    {
        milestone = 'handoff:event',
        prog = { to = 10 },
        journal = { phase = 10 },
    })

local finishQuest = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 11 },
        journal = { phase = 11 },
    })

-- The bed warps the sleeper into the SEQ_000 dream copy of Gridania.
local function enterTheDream(player)
    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 5, -33.709, 7.810, -1272.337, -0.810)
end

-- The dream's flavor crowd, shared by both Gridania town copies.
local dreamCrowd =
{
    ['Private_Area_Entrance_Etc5g1'] =
    {
        onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
        onTrigger = enterTheDream,
    },

    ['Gauwyn_The_Gannet'] =
    {
        onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
        onTrigger = quest:progressEvent('processEvent_010_2'),
    },

    ['Hildibrand_Acorn_Orchard'] =
    {
        onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
        onTrigger = quest:progressEvent('processEvent_010_3'),
    },

    ['Nashu_Mhakaracca'] =
    {
        onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
        onTrigger = quest:progressEvent('processEvent_010_4'),
    },

    ['Powle'] =
    {
        onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
        onTrigger = quest:progressEvent('processEvent_010_5'),
    },

    ['Aunillie'] =
    {
        onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
        onTrigger = quest:progressEvent('processEvent_010_6'),
    },
}

-- The shared crowd wins over a zone table's own entries for the same name.
local function addDreamCrowd(zoneNpcs)
    for name, route in pairs(dreamCrowd) do
        zoneNpcs[name] = route
    end

    return zoneNpcs
end

-- Nicoliaux answers in both Gridania town copies, so the action re-enters
-- whichever zone the sleeper woke in, on the spot they woke on.
local function wakeInTheRoost(player, npc)
    if wakeFromTheDream(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
        local pos = player:getPos()
        getWorldManager():changeZone(player, nil, 0, 15, pos[0], pos[1], pos[2], pos[3], player:getZoneId())
    end
end

-- Message 51148 names the Gridania aetheryte (1070) for the walk back.
local function turnInToVkorolon(player, npc)
    if finishQuest(player) == 'applied' then
        player:completeQuest(bahamut.quest.side.IN_PLAIN_SIGHT)
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.LOG_OUT_WITH_ITEM, bahamut.messageType.SYSTEM, bahamut.item.WANTED_GAUWYN_THE_GANNET, 1070)
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

quest.offers =
{
    -- Otopa Pottopa hands over the poster; the Roost bed and Vkorolon repeat
    -- where to read it, sharing the active tier the Otopa Pottopa bucket needs.
    {
        priority = bahamut.questPriority.ACTIVE,

        [bahamut.zone.GRIDANIA] =
        {
            ['Vkorolon'] = { onTrigger = pointToTheRoost },
            ['The_Roost_Bed'] =
            {
                onSpawnGraphic = 5,
                onTrigger = quest:noAction(),
            },
        },

        [bahamut.zone.ULDAH] =
        {
            ['Otopa_Pottopa'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromOtopaPottopa,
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

        [bahamut.zone.GRIDANIA] = addDreamCrowd(
            {
                ['Vkorolon'] = quest:progressEvent('processEvent_000_1'),
                ['Nicoliaux'] =
                {
                    onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                    onTrigger = quest:progressEvent('processEvent_010'),
                },

                onFinish =
                {
                    ['processEvent_010'] = wakeInTheRoost,
                },
            }),

        [bahamut.zone.GRIDANIA_206] = addDreamCrowd(
            {
                ['Nicoliaux'] =
                {
                    onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                    onTrigger = quest:progressEvent('processEvent_010'),
                },

                onFinish =
                {
                    ['processEvent_010'] = wakeInTheRoost,
                },
            }),

        [bahamut.zone.ULDAH] =
        {
            ['Otopa_Pottopa'] = quest:progressEvent('processEvent_000_1'),
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Vkorolon'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent_020'),
            },

            ['Nicoliaux'] = quest:progressEvent('processEvent_010_1'),

            onFinish =
            {
                ['processEvent_020'] = turnInToVkorolon,
            },
        },

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Nicoliaux'] = quest:progressEvent('processEvent_010_1'),
        },
    },
}

return quest
