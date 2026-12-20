-----------------------------------
-- Quest: Good Knight, Sweet Dreams
-- Quest ID: 110261
-- Quest Actor: Cnj300
-- Wiki: https://bahamut.miraheze.org/wiki/Good_Knight,_Sweet_Dreams
-- Seq 0: Soileine sends the conjurer to Brother Morys at Lifemend Stump
-- Seq 10: calm the elementals at Amberscale Rock
-- Seq 20: report to Soileine
-- Seq 30: Yuhelmeric at the Owl's Nest
-- Seq 40: the newly outfitted knight's Echo
-- Seq 50: Morys at the forest border
-- Seq 60: Soileine's reward
-- Seq 70: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.conjurer.GOOD_KNIGHT_SWEET_DREAMS, 'Quest/QuestDirectorCnj30001')

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (row for client_quest_id 110261).
    -- 1.23b pays EXP and gil; guild marks are not part of this patch.
    ['completion:event'] = { exp = 3420, gil = 30000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.conjurer.DENDROLOGICAL_DUTIES)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 60
end

quest.contentAreas =
{
    amberscale =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Cnj30001',
        content = 'SimpleContentCnj30001',
        contentZoneId = bahamut.zone.CENTRAL_SHROUD,
        from = 'currentArea',
    },
}

-- The Amberscale trigger, where the duty lands and returns.
local amberscaleEntry = { x = -543.790, y = 5.000, z = -511.350, rot = 0.000 }

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.MORYS, icon = bahamut.questIcon.MAP }, bahamut.enpcClass.SOILEINE },
        markers = { bahamut.journalMarker.goodKnightSweetDreams.OBJECTIVE },
    },

    [10] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Cnj300_Amberscale_Trigger' } },
        markers = { bahamut.journalMarker.goodKnightSweetDreams.OBJECTIVE2 },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.SOILEINE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.goodKnightSweetDreams.SOILEINE },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.YUHELMERIC, icon = bahamut.questIcon.MAP }, bahamut.enpcClass.SOILEINE },
        markers = { bahamut.journalMarker.goodKnightSweetDreams.OBJECTIVE3 },
    },

    [40] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NEWLY_OUTFITTED_KNIGHT, icon = bahamut.questIcon.MAP }, bahamut.enpcClass.YUHELMERIC },
        markers = { bahamut.journalMarker.goodKnightSweetDreams.NEWLY_OUTFITTED_KNIGHT },
    },

    [50] =
    {
        enpcs = { { enpc = bahamut.enpcClass.MORYS, icon = bahamut.questIcon.MAP }, bahamut.enpcClass.NEWLY_OUTFITTED_KNIGHT },
        markers = { bahamut.journalMarker.goodKnightSweetDreams.OBJECTIVE4 },
    },

    [60] =
    {
        enpcs = { { enpc = bahamut.enpcClass.SOILEINE, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.goodKnightSweetDreams.SOILEINE2 },
    },
}

quest.onEventStarted = quest:dutyResume(
    {
        prog = 10,
        content = 'SimpleContentCnj30001',
        -- cnj30020 is the duty's aftermath; it fades in after the return warp.
        aftermathEvent = 'processEvent020',
        to = 20,
        milestone = 'elementals:calmed',
        landing = amberscaleEntry,
        zone = bahamut.zone.CENTRAL_SHROUD,
    })

-- Event names: xivl-client-scripts:lua/registry.json (Cnj300 entries).
local soileineOfferOnTrigger = quest:offerStep('processEventSoileineStart', 'Cnj300')

-- A declined or lost duty keeps Prog 10, so the same push opens the next attempt.
local function amberscaleOnPush(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEvent015_1')
    local answer = quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer == 1 and bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        quest:enterContent(player, 'amberscale', amberscaleEntry)
    end
end

-- The knight's Echo goes on only on a yes; its scene plays inside the same event.
local knightEchoOnTrigger = quest:askStep('processEvent050', 50, 'knight:echo')

local soileineRewardOnTrigger = quest:completeAfterScene('processEvent070', 70)

-- Soileine also offers Dendrological Duties at the default tier.
quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Man0g1_Soileine'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = soileineOfferOnTrigger,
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

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Man0g1_Soileine'] = quest:progressEvent('processEvent010_2'),
        },

        [bahamut.zone.CENTRAL_SHROUD] =
        {
            ['Cnj300_Morys_Lifemend'] = { onTrigger = quest:sceneStep('processEvent010', 10, 'morys:lifemend') },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.CENTRAL_SHROUD] =
        {
            ['Cnj300_Amberscale_Trigger'] = { onPush = amberscaleOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Man0g1_Soileine'] = { onTrigger = quest:sceneStep('processEvent030', 30, 'soileine:report') },
        },
    },

    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Man0g1_Soileine'] = quest:progressEvent('processEvent030_2'),
        },

        [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] =
        {
            ['Gc_1000370'] = { onTrigger = quest:sceneStep('processEvent040', 40, 'yuhelmeric:briefed') },
        },
    },

    {
        check = function(player, prog)
            return prog == 40
        end,

        [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] =
        {
            ['Gc_1000370'] = quest:progressEvent('processEvent040_1'),
            ['Newly_Outfitted_Knight'] = { onTrigger = knightEchoOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 50
        end,

        [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] =
        {
            ['Newly_Outfitted_Knight'] = quest:progressEvent('processEvent050_6'),
        },

        [bahamut.zone.NORTH_SHROUD] =
        {
            ['Cnj300_Morys_Forest_Border'] = { onTrigger = quest:sceneStep('processEvent060', 60, 'morys:border') },
        },
    },

    {
        check = function(player, prog)
            return prog == 60 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Man0g1_Soileine'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = soileineRewardOnTrigger,
            },
        },
    },
}

return quest
