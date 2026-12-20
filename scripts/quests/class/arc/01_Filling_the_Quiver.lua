-----------------------------------
-- Quest: Filling the Quiver
-- Quest ID: 110160
-- Quest Actor: Arc200
-- Wiki: https://bahamut.miraheze.org/wiki/Filling_the_Quiver
-- Seq 0: Nonolato sends the archer to Keelty
-- Seq 10: meet Keelty's party at the North Shroud fence
-- Seq 20: drive the yarzon invaders from Fallgourd
-- Seq 30: Nonolato's reward
-- Seq 40: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.archer.FILLING_THE_QUIVER, 'Quest/QuestDirectorArc20001')

quest.rewards =
{
    -- The guild linkpearl comes with the offer in retail; acceptance is no transition, so the briefing carries it.
    ['keelty:briefed'] = { npcLinkshells = { bahamut.npcLinkshell.QUIVERS_HOLD } },
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (row for client_quest_id 110160).
    -- 1.23b pays EXP, gil and the bow; guild marks are not part of this patch.
    ['completion:event'] = { exp = 1760, gil = 20000, items = { { itemId = bahamut.item.ELM_VELOCITY_BOW } } },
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
    invaders =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Arc20001',
        content = 'SimpleContentArc20001',
        contentZoneId = bahamut.zone.NORTH_SHROUD,
        from = 'currentArea',
    },
}

-- The Fallgourd destination of marker 11016003, where the battle lands and returns.
local fallgourdEntry = { x = -1356.240, y = 31.527, z = -2104.540, rot = 0.000 }

local fenceTrigger = { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Arc200_Fence_Trigger' }

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.KEELTY, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.fillingTheQuiver.KEELTY },
    },

    [10] =
    {
        enpcs = { fenceTrigger, bahamut.enpcClass.KEELTY },
        markers = { bahamut.journalMarker.fillingTheQuiver.OBJECTIVE },
    },

    -- The battle is entered again from the fence, so its marker stays up.
    [20] =
    {
        enpcs = { fenceTrigger },
        markers =
        {
            bahamut.journalMarker.fillingTheQuiver.OBJECTIVE2,
            bahamut.journalMarker.fillingTheQuiver.OBJECTIVE,
        },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NONOLATO, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.fillingTheQuiver.NONOLATO },
    },
}

quest.onEventStarted = quest:dutyResume(
    {
        prog = 20,
        content = 'SimpleContentArc20001',
        -- arc20040 is the battle's aftermath; it fades in after the return warp.
        aftermathEvent = 'processEvent040',
        to = 30,
        milestone = 'invaders:defeated',
        landing = fallgourdEntry,
        zone = bahamut.zone.NORTH_SHROUD,
    })

-- Event names: xivl-client-scripts:lua/registry.json (Arc200 entries).
local nonolatoOfferOnTrigger = quest:offerStep('processEventNonolatoStart', 'Arc200')

local keeltyBriefingOnTrigger = quest:sceneStep('processEvent010', 10, 'keelty:briefed')

-- The rendezvous plays once; every push then ends in the join prompt, and the
-- after-warp lead-in plays only on a yes. Prog moves only once the scene closes.
local function fenceOnPush(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    if progFrom == 10 then
        quest:delegate(player, activeQuest, 'processEvent020')
    end

    local answer = quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass')
    if answer == 1 then
        -- The trailing false keeps the after-warp fade-in.
        quest:delegate(player, activeQuest, 'processEvent030', false)
    end

    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    if progFrom == 10 and quest:advanceTo(player, 20, 'fence:reached') ~= 'applied' then
        return
    end

    if answer == 1 then
        quest:enterContent(player, 'invaders', fallgourdEntry)
    end
end

-- Both answers to the closing question pay, so the result is not read.
local nonolatoRewardOnTrigger = quest:completeAfterScene('processEvent050', 40)

quest.offers =
{
    {
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Nonolato'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = nonolatoOfferOnTrigger,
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
            ['Keelty'] = { onTrigger = keeltyBriefingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 10 or prog == 20
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Keelty'] = quest:progressEvent('processEvent010_2'),
        },

        [bahamut.zone.NORTH_SHROUD] =
        {
            ['Arc200_Fence_Trigger'] = { onPush = fenceOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 30 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Nonolato'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = nonolatoRewardOnTrigger,
            },
        },
    },
}

return quest
