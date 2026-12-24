-----------------------------------
-- Quest: Private Eyes
-- Quest ID: 110839
-- Quest Actor: Etc5l1
-- Wiki: https://bahamut.miraheze.org/wiki/Private_Eyes
-- Seq 0: sleep in the Mizzenmast with the wanted poster
-- Seq 10: hear Abraham out
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.PRIVATE_EYES)

-- The Limsa cutscene push granted this reward directly; declaring it here
-- keeps the amount idempotent through the framework instead of the action.
quest.rewards =
{
    ['completion:event'] = { exp = 500 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.side.IN_PLAIN_SIGHT)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 10
end

quest.onAbandonQuest = function(player)
    local otopaPottopa = getWorldManager():getActorInWorldByUniqueId('Otopa_Pottopa')
    local mytesyn = getWorldManager():getActorInWorldByUniqueId('Mytesyn')
    local bertrand = getWorldManager():getActorInWorldByUniqueId('Bertrand')

    if otopaPottopa ~= nil and quest.canAcceptQuest(player) then
        otopaPottopa:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if mytesyn ~= nil then
        mytesyn:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end

    if bertrand ~= nil then
        bertrand:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

-- Message 51148: "Log out in the Mizzenmast (1070) with the Wanted poster...".
local function nameTheInn(player)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.LOG_OUT_WITH_ITEM, bahamut.messageType.SYSTEM, bahamut.item.WANTED_GAUWYN_THE_GANNET, 1070)
end

local function acceptFromOtopaPottopa(player, npc)
    local questActor = getStaticActor('Etc5l1')
    local hadPoster = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):hasItem(bahamut.item.WANTED_GAUWYN_THE_GANNET)
    local startEvent = hadPoster and 'processEventOTOPAPOTTOPAStart_2' or 'processEventOTOPAPOTTOPAStart'
    return quest:sequence(
        quest:event(startEvent):actor(questActor):expect(1),
        quest:lambda(function(acceptingPlayer)
            if acceptingPlayer:addQuest(bahamut.quest.side.PRIVATE_EYES) == false then
                return true
            end

            -- The poster is a key item rather than a declared reward.
            bahamut.questItems.giveNotice(acceptingPlayer, bahamut.item.WANTED_GAUWYN_THE_GANNET)
            npc:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
            nameTheInn(acceptingPlayer)
            return true
        end))
end

-- The bed carries the offer marker without a talk of its own.
local function holdTheBedMarker()
    return quest:noAction()
end

local advanceToTheInn = quest:transition(
    {
        milestone = 'handoff:event',
        prog = { to = 10 },
        journal = { phase = 10 },
    })

-- Bertrand's account puts the player in the inn room, so the action re-enters the
-- current zone in the private area the stakeout runs in.
local function stakeOutTheInn(player, npc)
    if advanceToTheInn(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
        local pos = player:getPos()
        getWorldManager():changeZone(player, nil, 0, 15, pos[0], pos[1], pos[2], pos[3], player:getZoneId())
    end
end

-- Abraham speaks for the static quest actor once the stakeout is running, the
-- way the offer named him.
local function hearAbrahamOut(player)
    return quest:event('processEvent_010_1'):actor(getStaticActor('Etc5l1'))
end

-- The client's answer to the instance-join confirm arrives as the
-- completion's trailing result, so a declined confirm must leave the
-- adventurer in place.
local function onAccepted(action)
    return function(player, npc, activeQuest, eventName, cause, result)
        if result == 1 then
            return action(player)
        end

        player:endEvent()
    end
end

local function enterTheStakeout(player)
    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 5, -220.948, 16.603, -92.863, -2.090)
end

local finishTheStakeout = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 11 },
        journal = { phase = 11 },
    })

-- Abraham's account at the cutscene push both closes the stakeout and turns
-- the quest in; retail has no separate report-then-turn-in action here.
local turnInAtCutscene = quest:turnIn(finishTheStakeout)

quest.offers =
{
    -- Otopa Pottopa hands over the poster; Mytesyn and the bed point at the inn.
    -- Both NPCs answer higher-tier routes of other quests, so the offer keeps
    -- its declared tier.
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Mytesyn'] = { onTrigger = nameTheInn },

            ['Mizzenmast_Bed'] =
            {
                onSpawnGraphic = 5,
                onTrigger = holdTheBedMarker,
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
    -- Sleep in the Mizzenmast with the poster and hear Bertrand out. Mytesyn and
    -- Otopa Pottopa are contested by other quests at their own tiers, so this
    -- section keeps the offer tier it was declared at.
    {
        priority = bahamut.questPriority.OFFER,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Mytesyn'] = quest:progressEvent('processEvent_000_1'),

            ['Bertrand'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            ['Abraham'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010_1'),
            },

            ['Private_Area_Entrance_Etc5l1'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onPush = quest:progressEvent('instanceAreaJoinAskInBasaClass'),
                onFinish = onAccepted(enterTheStakeout),
            },

            onFinish =
            {
                ['processEvent_010'] = stakeOutTheInn,
            },
        },

        [bahamut.zone.ULDAH] =
        {
            ['Otopa_Pottopa'] = quest:progressEvent('processEvent_000_1'),
        },

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Bertrand'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            ['Abraham'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010_1'),
            },

            ['Private_Area_Entrance_Etc5l1'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onPush = quest:progressEvent('instanceAreaJoinAskInBasaClass'),
                onFinish = onAccepted(enterTheStakeout),
            },

            onFinish =
            {
                ['processEvent_010'] = stakeOutTheInn,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Abraham'] = quest:progressEvent('processEvent_010_1'),

            ['Cutscene_Push_Trigger_Etc5l1'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onPush = quest:progressEvent('processEvent_020'),
                onFinish = { ['processEvent_020'] = turnInAtCutscene },
            },
        },

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Abraham'] = { onTrigger = hearAbrahamOut },

            ['Cutscene_Push_Trigger_Etc5l1'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onPush = quest:progressEvent('processEvent_020'),
                onFinish = { ['processEvent_020'] = turnInAtCutscene },
            },
        },
    },
}

return quest
