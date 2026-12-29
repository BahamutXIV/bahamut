-----------------------------------
-- Quest: All Bark and No Bite
-- Quest ID: 110080
-- Quest Actor: Gla200
-- Wiki: https://bahamut.miraheze.org/wiki/All_Bark_and_No_Bite
-- Seq 0: Lulutsu sends the gladiator into the Coliseum bout with the Ala Mhigan challenger
-- Seq 20: the bout is won; Lulutsu's reward
-- Seq 30: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.gladiator.ALL_BARK_AND_NO_BITE, 'Quest/QuestDirectorGla20001')

quest.rewards =
{
    -- The guild linkpearl comes with the offer in retail; acceptance is no transition, so the bout carries it.
    ['challenger:defeated'] = { npcLinkshells = { bahamut.npcLinkshell.COLISEUM } },
    -- 1.23b pays EXP, gil and the shortsword; guild marks are not part of this patch.
    ['completion:event'] = { exp = 1760, gil = 20000, items = { { itemId = bahamut.item.IRON_SHORTSWORD } } },
}

-- The offer waits on any city-state's level 13 story quest.
quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        (player:hasCompletedQuest(bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET) or
            player:hasCompletedQuest(bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS) or
            player:hasCompletedQuest(bahamut.quest.mainScenario.CALAMITY_COMETH))
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 20
end

quest.contentAreas =
{
    bout =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Gla20001',
        content = 'SimpleContentGla20001',
        contentZoneId = bahamut.zone.ULDAH_209,
        from = 'currentArea',
    },
}

-- The Coliseum destination of marker 11008001, where the bout lands.
local boutEntry = { x = -187.225, y = 190.150, z = 219.730, rot = 0.000 }

-- Lulutsu's own spawn (sql/actor_spawn_locations.sql row 178), where the bout returns.
local lulutsuPost = { x = -193.460, y = 195.050, z = 183.650, rot = 0.610 }

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.LULUTSU, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.allBarkAndNoBite.LULUTSU },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.LULUTSU, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.allBarkAndNoBite.LULUTSU },
    },
}

quest.onEventStarted = quest:dutyResume(
    {
        prog = 0,
        content = 'SimpleContentGla20001',
        -- gla20020 is the bout's aftermath; it fades in after the return warp.
        aftermathEvent = 'processEvent020',
        to = 20,
        milestone = 'challenger:defeated',
        landing = lulutsuPost,
        zone = bahamut.zone.ULDAH_209,
    })

local lulutsuOfferOnTrigger = quest:offerStep('processEventLulutsuStart', 'Gla200')

-- A lost bout keeps Prog 0, so the same talk opens the next attempt.
local function lulutsuBoutOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    if quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 or
        not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        player:endEvent()
        return
    end

    quest:delegate(player, activeQuest, 'processEvent010')
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    quest:enterContent(player, 'bout', boutEntry)
end

local lulutsuRewardOnTrigger = quest:completeInScene('processEvent030', 30)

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

-- Court in the Sands also routes Lulutsu at the default tier.
quest.sections =
{
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Lulutsu'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = lulutsuBoutOnTrigger,
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 20 and quest:meetsLevelRequirement(player)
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
