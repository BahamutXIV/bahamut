-----------------------------------
-- Quest: Two Sides to Every Chip
-- Quest ID: 110062
-- Quest Actor: Pgl306
-- Wiki: https://bahamut.miraheze.org/wiki/Two_Sides_to_Every_Chip
-- Seq 0: Hurrey at the Pugilists' Guild entrance
-- Seq 20: Hurrey's Echo
-- Seq 30: the Echo of Lady Lewena's handmaiden
-- Seq 40: the Silver Bazaar ambush beside Hurrey
-- Seq 50: Titinin's talk
-- Seq 60: Gagaruna's first scene
-- Seq 70: Gagaruna's second scene
-- Seq 80: Gagaruna's reward
-- Seq 90: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.pugilist.TWO_SIDES_TO_EVERY_CHIP, 'Quest/QuestDirectorPgl30601')

quest.rewards =
{
    -- 1.23b pays EXP and gil; guild marks are not part of this patch.
    ['completion:event'] = { exp = 4720, gil = 36000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.pugilist.HERE_THERE_BE_PIRATES)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 80
end

quest.contentAreas =
{
    ambush =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Pgl30601',
        content = 'SimpleContentPgl30601',
        contentZoneId = bahamut.zone.WESTERN_THANALAN,
        from = 'currentArea',
    },
}

-- The Silver Bazaar trigger's own spawn; the ambush lands and returns here.
local bazaarTrigger = { x = -1387.260, y = 56.000, z = 304.200, rot = 0.000 }

-- Own spawns of the Ul'dah speakers whose scenes fade in only after a warp.
local hurreyPost = { x = -178.460, y = 190.000, z = 102.620, rot = 0.000 }
local titininPost = { x = -170.630, y = 190.010, z = 117.150, rot = -1.580 }
local gagarunaPost = { x = -184.940, y = 190.550, z = 108.870, rot = 1.490 }

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.HURREY, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.GAGARUNA,
        },
        markers = { bahamut.journalMarker.twoSidesToEveryChip.OBJECTIVE },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.HURREY, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.twoSidesToEveryChip.HURREY },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.LEWENAS_HANDMAIDEN, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.twoSidesToEveryChip.LEWENAS_HANDMAIDEN },
    },

    [40] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Pgl306_Silver_Bazaar_Trigger' } },
        markers = { bahamut.journalMarker.twoSidesToEveryChip.OBJECTIVE2 },
    },

    [50] =
    {
        enpcs = { { enpc = bahamut.enpcClass.TITININ, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.twoSidesToEveryChip.TITININ },
    },

    [60] =
    {
        enpcs = { { enpc = bahamut.enpcClass.GAGARUNA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.twoSidesToEveryChip.GAGARUNA },
    },

    [70] =
    {
        enpcs = { { enpc = bahamut.enpcClass.GAGARUNA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.twoSidesToEveryChip.GAGARUNA },
    },

    [80] =
    {
        enpcs = { { enpc = bahamut.enpcClass.GAGARUNA, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.twoSidesToEveryChip.GAGARUNA },
    },
}

quest.onEventStarted = quest:dutyResume(
    {
        prog = 40,
        content = 'SimpleContentPgl30601',
        aftermathEvent = 'processEvent050',
        to = 50,
        milestone = 'almstakers:defeated',
        landing = bazaarTrigger,
        zone = bahamut.zone.WESTERN_THANALAN,
    })

local gagarunaOfferOnTrigger = quest:offerStep('processEventGagarunaStart', 'Pgl306')

-- An after-warp scene, so the player is re-placed at the speaker's post in Ul'dah.
local function newWarpSceneOnTrigger(eventName, post, to, milestone)
    return function(player, npc, activeQuest)
        local progFrom = quest:getProg(player)
        quest:delegate(player, activeQuest, eventName)
        player:endEvent()
        if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or
            quest:advanceTo(player, to, milestone) ~= 'applied' then
            return
        end

        getWorldManager():changeZone(player, nil, 0, 15, post.x, post.y, post.z, post.rot, bahamut.zone.ULDAH)
    end
end

-- A lost ambush keeps Prog 40, so the same trigger opens the next attempt.
local function silverBazaarOnPush(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    if quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 or
        not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        player:endEvent()
        return
    end

    player:endEvent()
    quest:enterContent(player, 'ambush', bazaarTrigger)
end

local function gagarunaResolveOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEvent080')
    player:endEvent()
    if bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        quest:advanceTo(player, 80, 'gagaruna:resolved')
    end
end

local gagarunaRewardOnTrigger = quest:completeInScene('processEvent090', 90)

-- The prerequisite chain keeps one guild offer open at a time, so the tier never ties.
quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.ULDAH] =
        {
            ['Gagaruna'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = gagarunaOfferOnTrigger,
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
            ['Pgl300_Hurrey'] = { onTrigger = newWarpSceneOnTrigger('processEvent020', hurreyPost, 20, 'hurrey:briefed') },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Pgl300_Hurrey'] = { onTrigger = quest:askStep('processEvent030', 30, 'hurrey:echo') },
        },
    },

    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Pgl306_Lewena_Handmaiden'] = { onTrigger = quest:askStep('processEvent040', 40, 'handmaiden:echo') },
        },
    },

    {
        check = function(player, prog)
            return prog == 40
        end,

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Pgl306_Silver_Bazaar_Trigger'] = { onPush = silverBazaarOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 50
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Titinin'] = { onTrigger = newWarpSceneOnTrigger('processEvent060', titininPost, 60, 'titinin:heard') },
        },
    },

    -- The Lancer quests hold Gagaruna at the default tier.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 60
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gagaruna'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = newWarpSceneOnTrigger('processEvent070', gagarunaPost, 70, 'gagaruna:heard'),
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 70
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gagaruna'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = gagarunaResolveOnTrigger,
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 80 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gagaruna'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = gagarunaRewardOnTrigger,
            },
        },
    },
}

return quest
