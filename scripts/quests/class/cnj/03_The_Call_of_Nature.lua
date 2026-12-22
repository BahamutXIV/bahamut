-----------------------------------
-- Quest: The Call of Nature
-- Quest ID: 110262
-- Quest Actor: Cnj306
-- Wiki: https://bahamut.miraheze.org/wiki/The_Call_of_Nature
-- Seq 0: receive Ingram's leather bag in Stillglade Fane
-- Seq 10: visit Amberscale Rock
-- Seq 20: enter Morys' escort
-- Seq 30: escort Morys through the ambush
-- Seq 40: return to Amberscale Rock
-- Seq 50: hear Morys' Echo
-- Seq 60: defeat the hungry dreadwolves
-- Seq 70: return to Ingram
-- Seq 80: report to Soileine
-- Seq 90: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.conjurer.THE_CALL_OF_NATURE, 'Quest/QuestDirectorCnj30601')

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/{quest-exp-rewards,quest-walkthroughs}.csv, client_quest_id 110262.
    ['completion:event'] =
    {
        exp = 4720,
        gil = 36000,
        -- Retain the bag receipt until settlement; abandonment also clears it.
        consume = { { itemId = bahamut.item.MYSTERIOUS_LEATHER_BAG, quantity = 1, package = bahamut.inventoryLocation.KEYITEMS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.conjurer.GOOD_KNIGHT_SWEET_DREAMS)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 80
end

quest.contentAreas =
{
    escort =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Cnj30601',
        content = 'SimpleContentCnj30601',
        contentZoneId = bahamut.zone.NORTH_SHROUD,
        from = 'currentArea',
    },
    wolves =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Cnj30602',
        content = 'SimpleContentCnj30602',
        director = 'Quest/QuestDirectorCnj30602',
        contentZoneId = bahamut.zone.CENTRAL_SHROUD,
        from = 'currentArea',
    },
}

-- X/Z: xivl-client-data:manifests/tables.json quest_marker.csv rows 11026203/06.
-- Y, rotation and private scene type 0 follow the existing Shroud/Fane scenes.
local escortEntry = { x = -1067.000, y = 32.000, z = -1765.000, rot = 0.000 }
local wolfEntry = { x = -580.000, y = 5.000, z = -444.000, rot = 0.000 }

local function trigger(uniqueId)
    return { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, uniqueId = uniqueId, icon = bahamut.questIcon.HIDE, talk = false, push = true }
end

-- Progress values bind the retail sequence to its journal markers.
quest.phases =
{
    [0] = { enpcs = { trigger('Cnj306_Fane_Entry'), bahamut.enpcClass.INGRAM }, markers = { bahamut.journalMarker.theCallOfNature.INGRAM } },
    [10] = { enpcs = { trigger('Cnj306_Amberscale') }, markers = { bahamut.journalMarker.theCallOfNature.AMBERSCALE } },
    [20] = { enpcs = { trigger('Cnj306_Escort_Entry') }, markers = { bahamut.journalMarker.theCallOfNature.ESCORT } },
    [30] = { enpcs = { trigger('Cnj306_Escort_Entry') }, markers = { bahamut.journalMarker.theCallOfNature.ESCORT } },
    [40] = { enpcs = { trigger('Cnj306_Amberscale') }, markers = { bahamut.journalMarker.theCallOfNature.AMBERSCALE_RETURN } },
    [50] = { enpcs = { bahamut.enpcClass.MORYS, trigger('Cnj306_Amberscale') }, markers = { bahamut.journalMarker.theCallOfNature.MORYS } },
    [60] = { enpcs = { trigger('Cnj306_Wolf_Entry') }, markers = { bahamut.journalMarker.theCallOfNature.WOLVES } },
    [70] = { enpcs = { trigger('Cnj306_Fane_Entry'), bahamut.enpcClass.INGRAM }, markers = { bahamut.journalMarker.theCallOfNature.INGRAM_RETURN } },
    [80] = { enpcs = { { enpc = bahamut.enpcClass.SOILEINE, icon = bahamut.questIcon.PLATE } }, markers = { bahamut.journalMarker.theCallOfNature.SOILEINE } },
    [90] = {},
}

quest.onAbandonQuest = function(player)
    player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(bahamut.item.MYSTERIOUS_LEATHER_BAG, 1)
    local area = player:getPrivateArea()
    if area ~= nil and area.name == 'PrivateAreaMasterPast' then
        local pos = player:getPos()
        getWorldManager():warpToPublicArea(player, pos[0], pos[1], pos[2], pos[3])
    end
end

local function advance(player, activeQuest, from, to, milestone, complete)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, from) then return false end

    local result = quest:transition(player,
        {
            milestone = milestone,
            prog = { from = from, to = to },
            journal = { phase = to },
            cause = 'coroutineComplete',
            complete = complete,
        }, activeQuest)
    if result == 'applied' and not complete then bahamut.quest.refreshENpcs(player:getQuest(quest.questId)) end

    return result == 'applied'
end

-- Client events: xivl-client-scripts:lua/registry.json, Cnj306.
quest.onEventStarted = function(player, actor)
    local activeQuest = player:getQuest(quest.questId)
    if activeQuest == nil then
        player:endEvent()
        return
    end

    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()
    local from = quest:getProg(player)
    if from ~= 30 and from ~= 60 then return end

    if not bahamut.quest.isSameRun(quest, player, activeQuest, from) then return end

    activeQuest:updateENpcs()
    waitForSignal(from == 30 and 'cnj306EscortComplete' or 'cnj306DreadwolvesDefeated')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, from) then return end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, from) then return end

    quest:delegate(player, activeQuest, from == 30 and 'processEvent040' or 'processEvent070')
    if not advance(player, activeQuest, from, from == 30 and 40 or 70,
            from == 30 and 'morys:escorted' or 'dreadwolves:defeated') then
        return
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    local post = from == 30 and escortEntry or wolfEntry
    getWorldManager():changeZone(player, nil, 0, 15, post.x, post.y, post.z, post.rot,
        from == 30 and bahamut.zone.NORTH_SHROUD or bahamut.zone.CENTRAL_SHROUD)
end

local function offer(player)
    local answer = quest:delegate(player, getStaticActor('Cnj306'), 'processEventSoileineStart')
    player:endEvent()
    if answer == 1 and quest.canAcceptQuest(player) then
        player:addQuest(quest.questId)
        local activeQuest = player:getQuest(quest.questId)
        if activeQuest ~= nil then bahamut.quest.refreshENpcs(activeQuest) end
    end
end

local function enterFane(player)
    player:endEvent()
    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 0, -346.000, 6.250, -1705.000, 0.000)
end

local function ingram(player, npc, activeQuest)
    local from = quest:getProg(player)
    quest:delegate(player, activeQuest, from == 0 and 'processEvent010' or 'processEvent080')
    if bahamut.quest.isSameRun(quest, player, activeQuest, from) and
        (from ~= 0 or bahamut.questItems.giveKeyItem(player, bahamut.item.MYSTERIOUS_LEATHER_BAG)) and
        advance(player, activeQuest, from, from == 0 and 10 or 80, from == 0 and 'ingram:bag' or 'ingram:reported') then
        getWorldManager():warpToPublicArea(player, -346.000, 6.250, -1705.000, 0.000)
    end

    player:endEvent()
end

local function amberscale(player, npc, activeQuest)
    local from = quest:getProg(player)
    if from == 10 then
        quest:delegate(player, activeQuest, 'processEvent020')
        advance(player, activeQuest, 10, 20, 'amberscale:visited')
    elseif from == 40 then
        if advance(player, activeQuest, 40, 50, 'amberscale:returned') then
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 0, -583.000, 5.000, -440.000, 0.000)
        end
    elseif from == 50 then
        getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 0, -583.000, 5.000, -440.000, 0.000)
    end

    player:endEvent()
end

local function enterDuty(player, npc, activeQuest)
    local from = quest:getProg(player)
    local answer = quest:delegate(player, activeQuest, from == 60 and 'contentsJoinAskInBasaClass' or 'processEvent025')
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, from) then
        player:endEvent()
        return
    end

    quest:delegate(player, activeQuest, from == 60 and 'processEvent060' or 'processEvent030')
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, from) then return end

    if from == 20 and not advance(player, activeQuest, 20, 30, 'escort:entered') then return end

    quest:enterContent(player, from == 60 and 'wolves' or 'escort', from == 60 and wolfEntry or escortEntry)
end

local function morysEcho(player, npc, activeQuest)
    local answer = quest:delegate(player, activeQuest, 'processEvent045')
    if answer == 1 and bahamut.quest.isSameRun(quest, player, activeQuest, 50) then
        quest:delegate(player, activeQuest, 'processEvent050')
        advance(player, activeQuest, 50, 60, 'morys:echo')
    end

    player:endEvent()
end

-- The reward answers only while the player is again a Conjurer of the offer
-- level; a class change pauses the quest instead of paying the new active class.
local function settle(player, npc, activeQuest)
    if not bahamut.questItems.has(player, bahamut.item.MYSTERIOUS_LEATHER_BAG) or
        bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    quest:delegate(player, activeQuest, 'processEvent095')
    if quest:meetsLevelRequirement(player) then
        advance(player, activeQuest, 80, 90, 'completion:event', true)
    end

    player:endEvent()
end

quest.offers =
{
    { [bahamut.zone.GRIDANIA_206] = { ['Man0g1_Soileine'] = { onSpawnGraphic = bahamut.questGraphic.AVAILABLE, onTrigger = offer } } },
}

quest.sections =
{
    {
        check = function(player, prog) return prog == 0 or prog == 70 end,
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Cnj306_Fane_Entry'] = { onPush = enterFane },
            ['Cnj306_Ingram'] = { onTrigger = ingram },
        },
    },
    {
        check = function(player, prog) return prog == 10 or prog == 40 or prog == 50 end,
        [bahamut.zone.CENTRAL_SHROUD] = { ['Cnj306_Amberscale'] = { onPush = amberscale } },
    },
    {
        check = function(player, prog) return prog == 20 or prog == 30 end,
        [bahamut.zone.NORTH_SHROUD] = { ['Cnj306_Escort_Entry'] = { onPush = enterDuty } },
    },
    {
        check = function(player, prog) return prog == 50 end,
        [bahamut.zone.CENTRAL_SHROUD] = { ['Cnj306_Morys'] = { onTrigger = morysEcho } },
    },
    {
        check = function(player, prog) return prog == 60 end,
        [bahamut.zone.CENTRAL_SHROUD] = { ['Cnj306_Wolf_Entry'] = { onPush = enterDuty } },
    },
    {
        check = function(player, prog) return prog == 80 and quest:meetsLevelRequirement(player) end,
        [bahamut.zone.GRIDANIA_206] = { ['Man0g1_Soileine'] = { onSpawnGraphic = bahamut.questGraphic.COMPLETE, onTrigger = settle } },
    },
}

return quest
