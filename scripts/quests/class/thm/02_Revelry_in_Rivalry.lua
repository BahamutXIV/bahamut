-----------------------------------
-- Quest: Revelry in Rivalry
-- Quest ID: 110241
-- Quest Actor: Thm300
-- Wiki: https://bahamut.miraheze.org/wiki/Revelry_in_Rivalry
-- Seq 0: the Ossuary rival in Ul'dah
-- Seq 5: Baderon in Limsa Lominsa
-- Seq 10: the Ignis Fatuus duty at the Lower La Noscea smith trigger
-- Seq 20: Bodenolf's report, by the smith's fate
-- Seq 21: Bodenolf's Echo
-- Seq 22: Yayake's talk
-- Seq 23: the rival's farewell
-- Seq 30: Yayake's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.class.thaumaturge.REVELRY_IN_RIVALRY, 'Quest/QuestDirectorThm30001')

-- The duty sets this when the smith outlives the Ignis Fatuus.
quest.flags =
{
    SmithSurvived = 0,
}

quest.rewards =
{
    -- 1.23b pays EXP and gil; guild marks are not part of this patch.
    ['completion:event'] = { exp = 3420, gil = 30000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.thaumaturge.THE_BIG_PAYBACK)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 30
end

quest.contentAreas =
{
    duty =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Thm30001',
        content = 'SimpleContentThm30001',
        contentZoneId = bahamut.zone.LOWER_LA_NOSCEA,
        from = 'currentArea',
    },
}

-- The duty lands on the smith trigger's own spot; the exit stands past its push circle.
local dutyEntry = { x = -494.716, y = 45.882, z = -385.102, rot = 0.000 }
local publicReturn = { x = -494.716, y = 45.882, z = -373.102, rot = 3.142 }

local smithSurvived = quest:flagCheck('SmithSurvived')
local smithLost = quest:flagCheck(nil, 'SmithSurvived')

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OVERWEENING_THAUMATURGE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.revelryInRivalry.OVERWEENING_THAUMATURGE },
    },

    [5] =
    {
        enpcs = { { enpc = bahamut.enpcClass.BADERON, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.revelryInRivalry.BADERON },
    },

    [10] =
    {
        enpcs = { { enpc = bahamut.enpcClass.BIZARRE_BLACKSMITH, icon = bahamut.questIcon.HIDE, talk = false, push = true } },
        markers = { bahamut.journalMarker.revelryInRivalry.OBJECTIVE },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.BODENOLF, icon = bahamut.questIcon.MAP } },
        markers =
        {
            { marker = bahamut.journalMarker.revelryInRivalry.BODENOLF,  when = smithLost },
            { marker = bahamut.journalMarker.revelryInRivalry.BODENOLF2, when = smithSurvived },
        },
    },

    [21] =
    {
        enpcs = { { enpc = bahamut.enpcClass.BODENOLF, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.revelryInRivalry.BODENOLF3 },
    },

    [22] =
    {
        enpcs = { { enpc = bahamut.enpcClass.YAYAKE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.revelryInRivalry.YAYAKE },
    },

    [23] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OVERWEENING_THAUMATURGE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.revelryInRivalry.OVERWEENING_THAUMATURGE2 },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.YAYAKE, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.revelryInRivalry.YAYAKE2 },
    },
}

local questKeyItems =
{
    bahamut.item.WRIT_OF_ACCESS,
}

-- The writ is this quest's proof; it does not outlive the run.
local function removeQuestKeyItems(player)
    bahamut.questItems.removeKeyItems(player, questKeyItems)
end

quest.onAbandonQuest = removeQuestKeyItems
quest.onCompleteQuest = removeQuestKeyItems

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.class.thaumaturge.REVELRY_IN_RIVALRY)
    if activeQuest == nil then
        player:endEvent()
        return
    end

    -- questBaseRewardSeting lifts the loading veil noticeEvent armed.
    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()

    -- Each park can outlive the run that entered the duty, so each step goes on
    -- only while that run is still at the duty step.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    waitForSignal(bahamut.instance.outcomes.SimpleContentThm30001.winSignal)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) or
        quest:advanceTo(player, 20, 'duty:won') ~= 'applied' then
        return
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, publicReturn.x, publicReturn.y, publicReturn.z, publicReturn.rot, bahamut.zone.LOWER_LA_NOSCEA)
end

local acceptFromYayake = quest:offerStep('processEventYayakeStart', 'Thm300')

local function bodenolfReportOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    local eventName = quest:getFlag(activeQuest, 'SmithSurvived') and 'processEvent028' or 'processEvent027'
    quest:delegate(player, activeQuest, eventName)
    player:endEvent()
    if bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        quest:advanceTo(player, 21, 'bodenolf:reported')
    end
end

local bodenolfEchoOnTrigger = quest:askStep('processEvent030', 22, 'bodenolf:echo')

-- A lost duty keeps Prog 10, so the same trigger asks again for the next attempt.
local function smithOnPush(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    local answer = quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    quest:enterContent(player, 'duty', dutyEntry)
end

local completeForYayake = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 30 },
        journal = { phase = 30 },
        complete = true,
    })

local function yayakeRewardOnFinish(player, npc, activeQuest)
    -- The reward answers only while the player is again a Thaumaturge of the offer
    -- level; a class change pauses the quest instead of paying the new active class.
    if not quest:meetsLevelRequirement(player) then
        return
    end

    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    if not quest:meetsLevelRequirement(player) then
        return
    end

    completeForYayake(player, npc, activeQuest)
end

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.ULDAH_209] =
        {
            ['Yayake'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromYayake,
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
            ['Thm300_Ossuary_Rival'] = { onTrigger = quest:sceneStep('processEvent020', 5, 'rival:met') },
        },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Baderon'] = { onTrigger = quest:sceneStep('processEvent025', 10, 'baderon:heard') },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.LOWER_LA_NOSCEA] =
        {
            ['Thm300_Smith_Trigger'] = { onPush = smithOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Bodenolf'] = { onTrigger = bodenolfReportOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 21
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Bodenolf'] = { onTrigger = bodenolfEchoOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 22
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Yayake'] = { onTrigger = quest:sceneStep('processEvent035', 23, 'yayake:heard') },
        },
    },

    {
        check = function(player, prog)
            return prog == 23
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Thm300_Ossuary_Rival'] = { onTrigger = quest:sceneStep('processEvent040', 30, 'rival:parted') },
        },
    },

    {
        check = function(player, prog)
            return prog == 30 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Yayake'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent050'),
            },

            onFinish =
            {
                ['processEvent050'] = yayakeRewardOnFinish,
            },
        },
    },
}

return quest
