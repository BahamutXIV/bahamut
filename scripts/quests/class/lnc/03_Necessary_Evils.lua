-----------------------------------
-- Quest: Necessary Evils
-- Quest ID: 110182
-- Quest Actor: Lnc306
-- Wiki: https://bahamut.miraheze.org/wiki/Necessary_Evils
-- Seq 0: Willelda sends the Wailer to J'moldva
-- Seq 10: guard the broker's caravan on the south road in Central Shroud
-- Seq 20: the brazen-faced broker's Echo
-- Seq 30: report to J'moldva
-- Seq 40: Willelda's reward
-- Seq 50: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.lancer.NECESSARY_EVILS, 'Quest/QuestDirectorLnc30601')

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (row for client_quest_id 110182).
    -- 1.23b pays EXP and gil; guild marks are not part of this patch.
    ['completion:event'] = { exp = 4720, gil = 36000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.lancer.CULTURE_SHOCK)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 40
end

quest.contentAreas =
{
    elemental =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Lnc30601',
        content = 'SimpleContentLnc30601',
        contentZoneId = bahamut.zone.CENTRAL_SHROUD,
        from = 'currentArea',
    },
}

-- The south road caravan trigger, where the battle lands and returns.
local caravanEntry = { x = 394.230, y = 5.455, z = -782.400, rot = 0.000 }

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.JMOLDVA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.necessaryEvils.JMOLDVA },
    },

    [10] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Lnc306_Caravan_Trigger' } },
        markers = { bahamut.journalMarker.necessaryEvils.OBJECTIVE },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.BRAZEN_FACED_BROKER, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.necessaryEvils.BRAZEN_FACED_BROKER },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.JMOLDVA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.necessaryEvils.JMOLDVA2 },
    },

    [40] =
    {
        enpcs = { { enpc = bahamut.enpcClass.WILLELDA, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.necessaryEvils.WILLELDA },
    },
}

quest.onEventStarted = quest:dutyResume(
    {
        prog = 10,
        content = 'SimpleContentLnc30601',
        -- lnc30630 is the campfire aftermath; it fades in after the return warp.
        aftermathEvent = 'processEvent030',
        to = 20,
        milestone = 'elemental:defeated',
        landing = caravanEntry,
        zone = bahamut.zone.CENTRAL_SHROUD,
    })

-- Event names: xivl-client-scripts:lua/registry.json (Lnc306 entries).
local willeldaOfferOnTrigger = quest:offerStep('processEventWilleldaStart', 'Lnc306')

-- A declined or lost battle keeps Prog 10, so the same push opens the next attempt.
local function caravanOnPush(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEvent020')
    local answer = quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer == 1 and bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        quest:enterContent(player, 'elemental', caravanEntry)
    end
end

-- The Echo goes on only on a yes; lnc30640 then plays as the remembered scene.
local function brokerEchoOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    local answer = quest:delegate(player, activeQuest, 'processEvent035')
    if answer == 1 then
        quest:delegate(player, activeQuest, 'processEvent040')
    end

    player:endEvent()
    if answer == 1 and bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        quest:advanceTo(player, 30, 'broker:echo')
    end
end

local willeldaRewardOnTrigger = quest:completeAfterScene('processEvent060', 50)

-- Willelda also offers A Wailing Welcome at the default tier.
quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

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
            ['Jmoldva'] = { onTrigger = quest:sceneStep('processEvent010', 10, 'jmoldva:briefed') },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.CENTRAL_SHROUD] =
        {
            ['Lnc306_Caravan_Trigger'] = { onPush = caravanOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.CENTRAL_SHROUD] =
        {
            ['Lnc306_Brazen_Broker'] = { onTrigger = brokerEchoOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Jmoldva'] = { onTrigger = quest:sceneStep('processEvent050', 40, 'jmoldva:report') },
        },
    },

    {
        check = function(player, prog)
            return prog == 40 and quest:meetsLevelRequirement(player)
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
