-----------------------------------
-- Quest: Unalienable Rights
-- Quest ID: 110081
-- Quest Actor: Gla300
-- Wiki: https://bahamut.miraheze.org/wiki/Unalienable_Rights
-- Seq 0: Miounne in Gridania
-- Seq 10: Willelda's choice
-- Seq 15: J'moldva's challenge behind the Bannock
-- Seq 20: J'moldva's Echo after the fight
-- Seq 30: the report to Lulutsu
-- Seq 40: Yoyobina's Echo
-- Seq 50: Yoyobina's follow-up
-- Seq 60: Lulutsu's reward
-- Seq 70: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.gladiator.UNALIENABLE_RIGHTS, 'Quest/QuestDirectorGla30001')

quest.rewards =
{
    -- 1.23b pays EXP and gil; guild marks are not part of this patch.
    ['completion:event'] = { exp = 3420, gil = 30000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.gladiator.ALL_BARK_AND_NO_BITE)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 60
end

quest.contentAreas =
{
    challenge =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Gla30001',
        content = 'SimpleContentGla30001',
        contentZoneId = bahamut.zone.GRIDANIA_206,
        from = 'currentArea',
    },
}

-- Willelda's own spawn; the challenge lands here and J'moldva stands at his post ahead.
local willeldaPost = { x = 179.150, y = 27.500, z = -1580.590, rot = -1.450 }

-- Yoyobina's own spawn; her after-warp scenes land the player back beside her.
local yoyobinaPost = { x = -186.340, y = 195.050, z = 188.810, rot = 0.000 }

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.MIOUNNE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.unalienableRights.MIOUNNE },
    },

    [10] =
    {
        enpcs = { { enpc = bahamut.enpcClass.WILLELDA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.unalienableRights.WILLELDA },
    },

    [15] =
    {
        enpcs = { { enpc = bahamut.enpcClass.JMOLDVA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.unalienableRights.JMOLDVA },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.JMOLDVA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.unalienableRights.JMOLDVA2 },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.LULUTSU, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.unalienableRights.LULUTSU },
    },

    [40] =
    {
        enpcs = { { enpc = bahamut.enpcClass.YOYOBINA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.unalienableRights.YOYOBINA },
    },

    [50] =
    {
        enpcs = { { enpc = bahamut.enpcClass.YOYOBINA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.unalienableRights.YOYOBINA2 },
    },

    [60] =
    {
        enpcs = { { enpc = bahamut.enpcClass.LULUTSU, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.unalienableRights.LULUTSU2 },
    },
}

quest.onEventStarted = quest:dutyResume(
    {
        prog = 15,
        content = 'SimpleContentGla30001',
        aftermathEvent = 'processEvent040',
        to = 20,
        milestone = 'jmoldva:defeated',
        landing = willeldaPost,
        zone = bahamut.zone.GRIDANIA_206,
    })

local lulutsuOfferOnTrigger = quest:offerStep('processEventLulutsuStart', 'Gla300')

-- These cutscenes fade in only after a warp, so the player is re-placed beside Yoyobina.
local function yoyobinaWarpScene(player, activeQuest, eventName, progFrom, to, milestone)
    quest:delegate(player, activeQuest, eventName)
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or
        quest:advanceTo(player, to, milestone) ~= 'applied' then
        return
    end

    getWorldManager():changeZone(player, nil, 0, 15, yoyobinaPost.x, yoyobinaPost.y, yoyobinaPost.z, yoyobinaPost.rot, bahamut.zone.ULDAH_209)
end

-- A lost challenge keeps Prog 15, so the same talk opens the next attempt.
local function jmoldvaChallengeOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    if quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 or
        not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        player:endEvent()
        return
    end

    quest:delegate(player, activeQuest, 'processEvent030')
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    quest:enterContent(player, 'challenge', willeldaPost)
end

local function yoyobinaEchoOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    if quest:delegate(player, activeQuest, 'processEvent065') ~= 1 or
        not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        player:endEvent()
        return
    end

    yoyobinaWarpScene(player, activeQuest, 'processEvent060', progFrom, 50, 'yoyobina:echo')
end

local function yoyobinaFollowUpOnTrigger(player, npc, activeQuest)
    yoyobinaWarpScene(player, activeQuest, 'processEvent070', quest:getProg(player), 60, 'yoyobina:heard')
end

local lulutsuRewardOnTrigger = quest:completeInScene('processEvent090', 70)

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
    -- The story quests hold Miounne at the higher tiers. The Lancer sections hold Willelda and J'moldva
    -- at the active tier in zone 206 and a variant entry outranks the city fallback, so these routes
    -- register there at the default tier: the Lancer step answers a shared step and the pair never ties.
    {
        priority = bahamut.questPriority.FALLBACK,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Miounne'] = { onTrigger = quest:sceneStep('processEvent020', 10, 'miounne:heard') },
        },
    },

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Willelda'] = { onTrigger = quest:askStep('processEvent025', 15, 'willelda:chosen') },
        },
    },

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 15
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Jmoldva'] = { onTrigger = jmoldvaChallengeOnTrigger },
        },
    },

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Jmoldva'] = { onTrigger = quest:askStep('processEvent050', 30, 'jmoldva:echo') },
        },
    },

    -- Court in the Sands also routes Lulutsu at the default tier.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Lulutsu'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:sceneStep('processEvent055', 40, 'lulutsu:reported'),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 40
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gla300_Yoyobina'] = { onTrigger = yoyobinaEchoOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 50
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gla300_Yoyobina'] = { onTrigger = yoyobinaFollowUpOnTrigger },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 60 and quest:meetsLevelRequirement(player)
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
