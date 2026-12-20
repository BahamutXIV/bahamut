-----------------------------------
-- Quest: A Wailing Welcome
-- Quest ID: 110180
-- Quest Actor: Lnc200
-- Wiki: https://bahamut.miraheze.org/wiki/A_Wailing_Welcome
-- Seq 0: Willelda sends the new Wailer to J'moldva in the barracks
-- Seq 10: J'moldva's ranging: cull the orchard chigoes at Lifemend Stump
-- Seq 20: report the ranging to J'moldva
-- Seq 30: Willelda's payment
-- Seq 40: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.lancer.A_WAILING_WELCOME, 'Quest/QuestDirectorLnc20001')

quest.rewards =
{
    -- The guild linkpearl comes with the offer in retail; acceptance is no transition, so the briefing carries it.
    ['jmoldva:briefed'] = { npcLinkshells = { bahamut.npcLinkshell.WAILING_BARRACKS } },
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (row for client_quest_id 110180).
    -- 1.23b pays EXP, gil and the guisarme; guild marks are not part of this patch.
    ['completion:event'] = { exp = 1760, gil = 20000, items = { { itemId = bahamut.item.IRON_GUISARME } } },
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
    return quest:getProg(player) == 30
end

quest.contentAreas =
{
    chigoes =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Lnc20001',
        content = 'SimpleContentLnc20001',
        contentZoneId = bahamut.zone.CENTRAL_SHROUD,
        from = 'currentArea',
    },
}

-- The Lifemend Stump destination of marker 11018002, where the ranging lands.
local rangingEntry = { x = -643.270, y = 20.217, z = -1061.140, rot = 0.000 }

-- J'moldva's own spawn in the barracks, where the ranging returns.
local jmoldvaPost = { x = 195.040, y = 27.900, z = -1591.100, rot = -0.150 }

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.JMOLDVA, icon = bahamut.questIcon.MAP }, bahamut.enpcClass.WILLELDA },
        markers = { bahamut.journalMarker.aWailingWelcome.JMOLDVA },
    },

    [10] =
    {
        enpcs = { { enpc = bahamut.enpcClass.JMOLDVA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.aWailingWelcome.OBJECTIVE },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.JMOLDVA, icon = bahamut.questIcon.MAP }, bahamut.enpcClass.WILLELDA },
        markers = { bahamut.journalMarker.aWailingWelcome.JMOLDVA2 },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.WILLELDA, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.aWailingWelcome.WILLELDA },
    },
}

quest.onEventStarted = quest:dutyResume(
    {
        prog = 10,
        content = 'SimpleContentLnc20001',
        -- lnc20020 is the ranging's aftermath; it fades in after the return warp.
        aftermathEvent = 'processEvent020',
        to = 20,
        milestone = 'chigoes:culled',
        landing = jmoldvaPost,
        zone = bahamut.zone.GRIDANIA_206,
    })

-- Event names: xivl-client-scripts:lua/registry.json (Lnc200 entries).
local willeldaOfferOnTrigger = quest:offerStep('processEventWilleldaStart', 'Lnc200')

-- The briefing and every later talk end in the join prompt, so a declined or
-- lost ranging is retried from J'moldva. Prog moves only once the scene closes.
local function jmoldvaOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    if progFrom == 0 then
        quest:delegate(player, activeQuest, 'processEvent010')
    end

    local answer = quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    if progFrom == 0 and quest:advanceTo(player, 10, 'jmoldva:briefed') ~= 'applied' then
        return
    end

    if answer == 1 then
        quest:enterContent(player, 'chigoes', rangingEntry)
    end
end

local jmoldvaReportOnTrigger = quest:sceneStep('processEvent030', 30, 'jmoldva:report')

local willeldaRewardOnTrigger = quest:completeAfterScene('processEvent040', 40)

quest.offers =
{
    {
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Willelda'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = willeldaOfferOnTrigger,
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
            ['Willelda'] = quest:progressEvent('processEvent005_2'),
            ['Jmoldva'] = { onTrigger = jmoldvaOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Jmoldva'] = { onTrigger = jmoldvaOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Willelda'] = quest:progressEvent('processEvent020_2'),
            ['Jmoldva'] = { onTrigger = jmoldvaReportOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 30 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Willelda'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = willeldaRewardOnTrigger,
            },
        },
    },
}

return quest
