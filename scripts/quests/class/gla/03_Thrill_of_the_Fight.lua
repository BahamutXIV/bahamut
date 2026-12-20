-----------------------------------
-- Quest: Thrill of the Fight
-- Quest ID: 110082
-- Quest Actor: Gla306
-- Wiki: https://bahamut.miraheze.org/wiki/Thrill_of_the_Fight
-- Seq 0: Yoyobina's first talk
-- Seq 5: Yoyobina's question and the bout with the Ala Mhigan bladedancer
-- Seq 23: Yoyobina at her second spot
-- Seq 24: the Ala Mhigan challenger's Echo and bout
-- Seq 30: Yoyobina at her second spot again
-- Seq 40: the Coliseum stands
-- Seq 45: the second Ala Mhigan challenger Echo
-- Seq 50: the Silver Bazaar Echo in Western Thanalan
-- Seq 55: Lulutsu's reward
-- Seq 60: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.gladiator.THRILL_OF_THE_FIGHT, 'Quest/QuestDirectorGla30601')

quest.rewards =
{
    -- 1.23b pays EXP and gil; guild marks are not part of this patch.
    ['completion:event'] = { exp = 4720, gil = 36000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.gladiator.UNALIENABLE_RIGHTS)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 55
end

quest.contentAreas =
{
    bladedancer =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Gla30601',
        content = 'SimpleContentGla30601',
        contentZoneId = bahamut.zone.ULDAH_209,
        from = 'currentArea',
    },

    challenger =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Gla30602',
        content = 'SimpleContentGla30602',
        contentZoneId = bahamut.zone.ULDAH_209,
        from = 'currentArea',
        director = 'Quest/QuestDirectorGla30602',
    },
}

-- The Coliseum destination of marker 11008001, where both bouts land.
local boutEntry = { x = -187.225, y = 190.150, z = 219.730, rot = 0.000 }

-- Own spawns of the speakers and triggers whose scenes fade in only after a warp.
local yoyobinaSecondPost = { x = -177.120, y = 195.050, z = 221.190, rot = 0.000 }
local standsTrigger = { x = -185.260, y = 195.050, z = 179.740, rot = 0.000 }
local challengerSecondPost = { x = -177.400, y = 195.050, z = 222.470, rot = 0.000 }
local bazaarTrigger = { x = -1342.940, y = 56.000, z = 487.890, rot = 0.000 }

-- Both bouts share the quest's notice hook; the Prog that entered one names it.
local bouts =
{
    [5] =
    {
        winSignal = 'gla306BladedancerDefeated',
        aftermath = 'processEvent020',
        to = 23,
        milestone = 'bladedancer:defeated',
    },

    [24] =
    {
        winSignal = 'gla306ChallengerDefeated',
        to = 30,
        milestone = 'challenger:defeated',
    },
}

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.YOYOBINA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.thrillOfTheFight.YOYOBINA },
    },

    [5] =
    {
        enpcs = { { enpc = bahamut.enpcClass.YOYOBINA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.thrillOfTheFight.YOYOBINA2 },
    },

    [23] =
    {
        enpcs = { { enpc = bahamut.enpcClass.YOYOBINA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.thrillOfTheFight.YOYOBINA3 },
    },

    [24] =
    {
        enpcs = { { enpc = bahamut.enpcClass.ALA_MHIGAN_CHALLENGER, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.thrillOfTheFight.ALA_MHIGAN_CHALLENGER },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.YOYOBINA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.thrillOfTheFight.YOYOBINA4 },
    },

    [40] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Gla306_Stands_Trigger' } },
        markers = { bahamut.journalMarker.thrillOfTheFight.OBJECTIVE },
    },

    [45] =
    {
        enpcs = { { enpc = bahamut.enpcClass.ALA_MHIGAN_CHALLENGER, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.thrillOfTheFight.ALA_MHIGAN_CHALLENGER2 },
    },

    [50] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Gla306_Silver_Bazaar_Trigger' } },
        markers = { bahamut.journalMarker.thrillOfTheFight.OBJECTIVE2 },
    },

    [55] =
    {
        enpcs = { { enpc = bahamut.enpcClass.LULUTSU, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.thrillOfTheFight.LULUTSU },
    },
}

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.class.gladiator.THRILL_OF_THE_FIGHT)
    if activeQuest == nil then
        player:endEvent()
        return
    end

    -- questBaseRewardSeting lifts the loading veil noticeEvent armed.
    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()

    local boutProg = quest:getProg(player)
    local bout = bouts[boutProg]
    -- Each park can outlive the run that entered the bout, so each step goes on
    -- only while that run is still at the bout step.
    if bout == nil or not bahamut.quest.isSameRun(quest, player, activeQuest, boutProg) then
        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    waitForSignal(bout.winSignal)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, boutProg) then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, boutProg) then
        return
    end

    if bout.aftermath ~= nil then
        quest:delegate(player, activeQuest, bout.aftermath)
    end

    if not bahamut.quest.isSameRun(quest, player, activeQuest, boutProg) or
        quest:advanceTo(player, bout.to, bout.milestone) ~= 'applied' then
        return
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, yoyobinaSecondPost.x, yoyobinaSecondPost.y, yoyobinaSecondPost.z, yoyobinaSecondPost.rot, bahamut.zone.ULDAH_209)
end

local lulutsuOfferOnTrigger = quest:offerStep('processEventLulutsuStart', 'Gla306')

local yoyobinaFirstOnTrigger = quest:sceneStep('processEvent003', 5, 'yoyobina:met')

local yoyobinaSecondOnTrigger = quest:sceneStep('processEvent023', 24, 'yoyobina:moved')

-- Opens a bout after its gate scene; a lost bout keeps the Prog, so the same talk retries.
local function enterBout(player, activeQuest, progFrom, gateEvent, entryScene, areaName)
    if quest:delegate(player, activeQuest, gateEvent) ~= 1 or
        not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or
        quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 or
        not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        player:endEvent()
        return
    end

    quest:delegate(player, activeQuest, entryScene)
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    quest:enterContent(player, areaName, boutEntry)
end

local function yoyobinaBoutOnTrigger(player, npc, activeQuest)
    enterBout(player, activeQuest, quest:getProg(player), 'processEvent005', 'processEvent010', 'bladedancer')
end

local function challengerBoutOnTrigger(player, npc, activeQuest)
    enterBout(player, activeQuest, quest:getProg(player), 'processEvent024', 'processEvent020_999', 'challenger')
end

-- An after-warp scene, so the player is re-placed at the scene's own spot.
local function newWarpSceneOnTrigger(eventName, spot, zoneId, to, milestone, askFirst)
    return function(player, npc, activeQuest)
        local progFrom = quest:getProg(player)
        if quest:delegate(player, activeQuest, eventName) ~= 1 and askFirst then
            player:endEvent()
            return
        end

        player:endEvent()
        if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or
            quest:advanceTo(player, to, milestone) ~= 'applied' then
            return
        end

        getWorldManager():changeZone(player, nil, 0, 15, spot.x, spot.y, spot.z, spot.rot, zoneId)
    end
end

local lulutsuRewardOnTrigger = quest:completeInScene('processEvent055', 60)

-- The prerequisite chain keeps one guild offer open at a time, so the tier never ties.
quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.ULDAH] =
        {
            ['Lulutsu'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = lulutsuOfferOnTrigger,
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

        [bahamut.zone.ULDAH] =
        {
            ['Gla300_Yoyobina'] = { onTrigger = yoyobinaFirstOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gla300_Yoyobina'] = { onTrigger = yoyobinaBoutOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 23
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gla306_Yoyobina_Second'] = { onTrigger = yoyobinaSecondOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 24
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gla306_Echo_Challenger'] = { onTrigger = challengerBoutOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gla306_Yoyobina_Second'] =
            {
                onTrigger = newWarpSceneOnTrigger('processEvent030', yoyobinaSecondPost, bahamut.zone.ULDAH_209, 40, 'yoyobina:reunited'),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 40
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gla306_Stands_Trigger'] =
            {
                onPush = newWarpSceneOnTrigger('processEvent040', standsTrigger, bahamut.zone.ULDAH_209, 45, 'stands:watched'),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 45
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gla306_Echo_Challenger_Second'] =
            {
                onTrigger = newWarpSceneOnTrigger('processEvent045', challengerSecondPost, bahamut.zone.ULDAH_209, 50, 'challenger:echo', true),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 50
        end,

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Gla306_Silver_Bazaar_Trigger'] =
            {
                onPush = newWarpSceneOnTrigger('processEvent050', bazaarTrigger, bahamut.zone.WESTERN_THANALAN, 55, 'bazaar:echo'),
            },
        },
    },

    -- Court in the Sands also routes Lulutsu at the default tier.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 55 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Lulutsu'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = lulutsuRewardOnTrigger,
            },
        },
    },
}

return quest
