-----------------------------------
-- Quest: Law and the Order
-- Quest ID: 110242
-- Quest Actor: Thm306
-- Wiki: https://bahamut.miraheze.org/wiki/Law_and_the_Order
-- Seq 0: I'llofii's briefing in Ul'dah
-- Seq 5: the rival at the Western Thanalan wreck site
-- Seq 10: the rival's challenge and the duel
-- Seq 20: I'llofii's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.class.thaumaturge.LAW_AND_THE_ORDER, 'Quest/QuestDirectorThm30601')

quest.rewards =
{
    -- 1.23b pays EXP and gil; guild marks are not part of this patch.
    ['completion:event'] = { exp = 4720, gil = 36000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.thaumaturge.REVELRY_IN_RIVALRY)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 20
end

quest.contentAreas =
{
    duel =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Thm30601',
        content = 'SimpleContentThm30601',
        contentZoneId = bahamut.zone.WESTERN_THANALAN,
        from = 'currentArea',
    },
}

-- The rival's own spawn at the wreck site, where the duel lands and returns.
local wreckSite = { x = -1849.756, y = 24.922, z = -284.174, rot = 0.000 }

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.ILLOFII, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.lawAndTheOrder.ILLOFII },
    },

    [5] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OVERWEENING_THAUMATURGE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.lawAndTheOrder.OVERWEENING_THAUMATURGE },
    },

    -- A lost duel keeps this step, so the rival is talked to again.
    [10] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OVERWEENING_THAUMATURGE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.lawAndTheOrder.OVERWEENING_THAUMATURGE2 },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.ILLOFII, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.lawAndTheOrder.ILLOFII2 },
    },
}

quest.onEventStarted = quest:dutyResume(
    {
        prog = 10,
        content = 'SimpleContentThm30601',
        -- Event 050 is the duel's aftermath; it fades in after the return warp.
        aftermathEvent = 'processEvent050',
        to = 20,
        milestone = 'duel:won',
        landing = wreckSite,
        zone = bahamut.zone.WESTERN_THANALAN,
    })

local acceptFromYayake = quest:offerStep('processEventYayakeStart', 'Thm306')

local illofiiBriefingOnTrigger = quest:sceneStep('processEvent020', 5, 'illofii:briefed')
local rivalMeetingOnTrigger = quest:sceneStep('processEvent030', 10, 'rival:met')

-- The challenge ends in a question and the duel follows a yes. A lost duel keeps
-- Prog 10, so the same talk asks again.
local function rivalChallengeOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    if quest:delegate(player, activeQuest, 'processEvent035') ~= 1 or
        not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        player:endEvent()
        return
    end

    -- The trailing false keeps the after-warp fade-in.
    quest:delegate(player, activeQuest, 'processEvent040', false)
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    quest:enterContent(player, 'duel', wreckSite)
end

local completeForIllofii = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 20 },
        journal = { phase = 20 },
        complete = true,
    })

local function illofiiRewardOnFinish(player, npc, activeQuest)
    -- The reward answers only while the player is again a Thaumaturge of the offer
    -- level; a class change pauses the quest instead of paying the new active class.
    if not quest:meetsLevelRequirement(player) then
        return
    end

    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    if not quest:meetsLevelRequirement(player) then
        return
    end

    completeForIllofii(player, npc, activeQuest)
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
            ['Illofii'] = { onTrigger = illofiiBriefingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Thm306_Wreck_Rival'] = { onTrigger = rivalMeetingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Thm306_Wreck_Rival'] = { onTrigger = rivalChallengeOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 20 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Illofii'] = quest:progressEvent('processEvent060'),

            onFinish =
            {
                ['processEvent060'] = illofiiRewardOnFinish,
            },
        },
    },
}

return quest
