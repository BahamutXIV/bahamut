-----------------------------------
-- Quest: Captain's Orders
-- Quest ID: 110102
-- Quest Actor: Exc306
-- Wiki: https://bahamut.miraheze.org/wiki/Captain%27s_Orders
-- Seq 0: enter the southern door
-- Seq 10: endure Moenskaet's first encounter
-- Seq 20: examine the barrel
-- Seq 30: return to the guild
-- Seq 40: speak with Waekbyrt in the guild instance
-- Seq 50: visit the lounge
-- Seq 60: visit the deck and obtain the register
-- Seq 70: defeat Moenskaet and his hands
-- Seq 80: hear Rostnsthal's Echo
-- Seq 90: report to Waekbyrt
-- Seq 100: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.marauder.CAPTAINS_ORDERS, 'Quest/QuestDirectorExc30601')

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/{quest-exp-rewards,quest-walkthroughs}.csv, client_quest_id 110102.
    ['completion:event'] =
    {
        exp = 4720,
        gil = 36000,
        -- Retain the register receipt until settlement; abandonment also clears it.
        consume = { { itemId = bahamut.item.KRAKEN_REGISTER, quantity = 1, package = bahamut.inventoryLocation.KEYITEMS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.marauder.TWO_MAN_CREW)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 90
end

quest.contentAreas =
{
    timed =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Exc30601',
        content = 'SimpleContentExc30601',
        contentZoneId = bahamut.zone.LIMSA_LOMINSA_230,
        from = 'currentArea',
    },
    victory =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Exc30602',
        content = 'SimpleContentExc30602',
        director = 'Quest/QuestDirectorExc30602',
        contentZoneId = bahamut.zone.LIMSA_LOMINSA_230,
        from = 'currentArea',
    },
}

-- Marker X/Z: xivl-client-data:manifests/tables.json quest_marker.csv rows 11010201/07.
-- Duty origin Y/rotation and guild scene type 8 use the existing Limsa guild area.
local door = { x = -779.1991, y = 7.350, z = 386.500, rot = 0.000 }

local function trigger(uniqueId)
    return { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, uniqueId = uniqueId, icon = bahamut.questIcon.HIDE, talk = false, push = true }
end

-- Server progress numbers bind the client event sequence to the marker rows.
quest.phases =
{
    [0] = { enpcs = { trigger('Exc306_First_Door') }, markers = { bahamut.journalMarker.captainsOrders.FIRST_DOOR } },
    [10] = { enpcs = { trigger('Exc306_First_Door') }, markers = { bahamut.journalMarker.captainsOrders.FIRST_DOOR } },
    [20] = { enpcs = { trigger('Exc306_Barrel') }, markers = { bahamut.journalMarker.captainsOrders.BARREL } },
    [30] = { enpcs = { trigger('Exc306_Guild_Entry') }, markers = { bahamut.journalMarker.captainsOrders.GUILD } },
    [40] = { enpcs = { bahamut.enpcClass.WAEKBYRT, trigger('Exc306_Guild_Entry') }, markers = { bahamut.journalMarker.captainsOrders.WAEKBYRT } },
    [50] = { enpcs = { trigger('Exc306_Lounge'), trigger('Exc306_Guild_Entry') }, markers = { bahamut.journalMarker.captainsOrders.LOUNGE } },
    [60] = { enpcs = { trigger('Exc306_Deck'), trigger('Exc306_Guild_Entry') }, markers = { bahamut.journalMarker.captainsOrders.DECK } },
    [70] = { enpcs = { trigger('Exc306_Second_Door'), trigger('Exc306_Guild_Entry') }, markers = { bahamut.journalMarker.captainsOrders.SECOND_DOOR } },
    [80] = { enpcs = { bahamut.enpcClass.ROSTNSTHAL, trigger('Exc306_Guild_Entry') }, markers = { bahamut.journalMarker.captainsOrders.ROSTNSTHAL_FINAL } },
    [90] = { enpcs = { { enpc = bahamut.enpcClass.WAEKBYRT, icon = bahamut.questIcon.PLATE }, trigger('Exc306_Guild_Entry') }, markers = { bahamut.journalMarker.captainsOrders.WAEKBYRT_FINAL } },
    [100] = {},
}

quest.onAbandonQuest = function(player)
    player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(bahamut.item.KRAKEN_REGISTER, 1)
    local area = player:getPrivateArea()
    if area ~= nil and area.name == 'PrivateAreaMasterPast' then
        getWorldManager():warpToPublicArea(player, -753.290, 7.350, 368.390, 0.000)
    end
end

local function advance(player, activeQuest, from, to, milestone, complete)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, from) then
        return false
    end

    local result = quest:transition(player,
        {
            milestone = milestone,
            prog = { from = from, to = to },
            journal = { phase = to },
            cause = 'coroutineComplete',
            complete = complete,
        }, activeQuest)
    if result == 'applied' and not complete then
        bahamut.quest.refreshENpcs(player:getQuest(quest.questId))
    end

    -- Native settlement queues the payout and completion with the session.
    return result == 'applied' or (complete and result == 'queued')
end

-- Client events: xivl-client-scripts:lua/registry.json, Exc306.
quest.onEventStarted = function(player, actor)
    local activeQuest = player:getQuest(quest.questId)
    if activeQuest == nil then
        player:endEvent()
        return
    end

    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()
    local from = quest:getProg(player)
    if from ~= 10 and from ~= 70 then
        return
    end

    if not bahamut.quest.isSameRun(quest, player, activeQuest, from) then return end

    activeQuest:updateENpcs()
    waitForSignal(from == 10 and 'exc306TimedEncounterEnded' or 'exc306CrewDefeated')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, from) then return end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, from) then return end

    quest:delegate(player, activeQuest, from == 10 and 'processEvent020' or 'processEvent060')
    if not advance(player, activeQuest, from, from == 10 and 20 or 80,
            from == 10 and 'moenskaet:endured' or 'moenskaet:defeated') then
        return
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    -- Return to the door after the first bout, guild scene after the second.
    getWorldManager():changeZone(player, from == 70 and 'PrivateAreaMasterPast' or nil, from == 70 and 8 or 0, 15,
        door.x, door.y, door.z, door.rot, bahamut.zone.LIMSA_LOMINSA_230)
end

local function offer(player)
    local answer = quest:delegate(player, getStaticActor('Exc306'), 'processEventWaekbyrtStart')
    player:endEvent()
    if answer == 1 and quest.canAcceptQuest(player) then
        player:addQuest(quest.questId)
        local activeQuest = player:getQuest(quest.questId)
        if activeQuest ~= nil then bahamut.quest.refreshENpcs(activeQuest) end
    end
end

local function enterDuty(player, npc, activeQuest)
    local from = quest:getProg(player)
    local answer = quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass')
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, from) then
        player:endEvent()
        return
    end

    quest:delegate(player, activeQuest, from == 70 and 'processEvent050' or 'processEvent010', 1)
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, from) then return end

    if from == 0 and not advance(player, activeQuest, 0, 10, 'door:entered') then return end

    quest:enterContent(player, from == 70 and 'victory' or 'timed', door)
end

local function enterGuild(player, npc, activeQuest)
    if quest:getProg(player) == 30 and not advance(player, activeQuest, 30, 40, 'guild:entered') then
        player:endEvent()
        return
    end

    player:endEvent()
    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 8, -753.290, 7.350, 368.390, 0.000)
end

local function scene(eventName, from, to, milestone, itemId, expectYes)
    return function(player, npc, activeQuest)
        local result = quest:delegate(player, activeQuest, eventName)
        if expectYes and result ~= 1 then
            player:endEvent()
            return
        end

        if bahamut.quest.isSameRun(quest, player, activeQuest, from) and
            (itemId == nil or bahamut.questItems.giveKeyItem(player, itemId)) then
            advance(player, activeQuest, from, to, milestone)
        end

        player:endEvent()
    end
end

local function settle(player, npc, activeQuest)
    if not bahamut.questItems.has(player, bahamut.item.KRAKEN_REGISTER) or
        bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    quest:delegate(player, activeQuest, 'processEvent080')
    -- The reward answers only while the player is again a Marauder of the offer
    -- level; a class change pauses the quest instead of paying the new active class.
    if quest:meetsLevelRequirement(player) and advance(player, activeQuest, 90, 100, 'completion:event', true) then
        getWorldManager():warpToPublicArea(player, -752.530, 7.350, 382.140, 0.000)
    end

    player:endEvent()
end

quest.offers =
{
    { [bahamut.zone.LIMSA_LOMINSA_230] = { ['Waekbyrt'] = { onSpawnGraphic = bahamut.questGraphic.AVAILABLE, onTrigger = offer } } },
}

quest.sections =
{
    {
        check = function(player, prog) return prog == 0 or prog == 10 end,
        [bahamut.zone.LIMSA_LOMINSA_230] = { ['Exc306_First_Door'] = { onPush = enterDuty } },
    },
    {
        check = function(player, prog) return prog == 20 end,
        [bahamut.zone.LIMSA_LOMINSA_230] = { ['Exc306_Barrel'] = { onPush = scene('processEvent030', 20, 30, 'barrel:examined') } },
    },
    {
        check = function(player, prog) return prog >= 30 and prog <= 90 end,
        [bahamut.zone.LIMSA_LOMINSA_230] = { ['Exc306_Guild_Entry'] = { onPush = enterGuild } },
    },
    {
        check = function(player, prog) return prog == 40 end,
        [bahamut.zone.LIMSA_LOMINSA_230] = { ['Exc306_Waekbyrt'] = { onTrigger = scene('processEvent033', 40, 50, 'waekbyrt:briefed') } },
    },
    {
        check = function(player, prog) return prog == 50 end,
        [bahamut.zone.LIMSA_LOMINSA_230] = { ['Exc306_Lounge'] = { onPush = scene('processEvent035', 50, 60, 'lounge:visited') } },
    },
    {
        check = function(player, prog) return prog == 60 end,
        [bahamut.zone.LIMSA_LOMINSA_230] = { ['Exc306_Deck'] = { onPush = scene('processEvent040', 60, 70, 'deck:visited', bahamut.item.KRAKEN_REGISTER) } },
    },
    {
        check = function(player, prog) return prog == 70 end,
        [bahamut.zone.LIMSA_LOMINSA_230] = { ['Exc306_Second_Door'] = { onPush = enterDuty } },
    },
    {
        check = function(player, prog) return prog == 80 end,
        [bahamut.zone.LIMSA_LOMINSA_230] = { ['Exc306_Rostnsthal'] = { onTrigger = scene('processEvent070', 80, 90, 'rostnsthal:echo', nil, true) } },
    },
    {
        check = function(player, prog) return prog == 90 and quest:meetsLevelRequirement(player) end,
        [bahamut.zone.LIMSA_LOMINSA_230] = { ['Exc306_Waekbyrt'] = { onSpawnGraphic = bahamut.questGraphic.COMPLETE, onTrigger = settle } },
    },
}

return quest
