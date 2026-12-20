-----------------------------------
-- Quest: The Big Payback
-- Quest ID: 110240
-- Quest Actor: Thm200
-- Wiki: https://bahamut.miraheze.org/wiki/The_Big_Payback
-- Seq 0: I'llofii's briefing in Ul'dah
-- Seq 5: the vengeance duty at the Western Thanalan trigger
-- Seq 20: I'llofii's report and reward
-----------------------------------

local quest = Quest:new(bahamut.quest.class.thaumaturge.THE_BIG_PAYBACK, 'Quest/QuestDirectorThm20001')

quest.rewards =
{
    -- The guild linkpearl comes with the offer in retail; acceptance is no transition, so the briefing carries it.
    ['illofii:briefed'] = { npcLinkshells = { bahamut.npcLinkshell.ARRZANETH_OSSUARY } },
    -- 1.23b pays EXP, gil and the Wind Brand; guild marks are not part of this patch.
    ['completion:event'] = { exp = 1760, gil = 20000, items = { { itemId = bahamut.item.WIND_BRAND } } },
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
    duty =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Thm20001',
        content = 'SimpleContentThm20001',
        contentZoneId = bahamut.zone.WESTERN_THANALAN,
        from = 'currentArea',
    },
}

-- The duty lands on the vengeance trigger's own spot; the exit stands past its push circle.
local dutyEntry = { x = -1229.530, y = 57.000, z = -310.290, rot = 0.000 }
local publicReturn = { x = -1229.530, y = 57.000, z = -298.290, rot = 3.142 }

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.ILLOFII, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.theBigPayback.ILLOFII },
    },

    [5] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Thm200_Vengeance_Trigger' } },
        markers = { bahamut.journalMarker.theBigPayback.OBJECTIVE },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.ILLOFII, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.theBigPayback.ILLOFII2 },
    },
}

local questKeyItems =
{
    bahamut.item.TWISTED_ALDGOAT_HORN,
}

-- The horn is this quest's proof; it does not outlive the run.
local function removeQuestKeyItems(player)
    bahamut.questItems.removeKeyItems(player, questKeyItems)
end

quest.onAbandonQuest = removeQuestKeyItems
quest.onCompleteQuest = removeQuestKeyItems

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.class.thaumaturge.THE_BIG_PAYBACK)
    if activeQuest == nil then
        player:endEvent()
        return
    end

    -- questBaseRewardSeting lifts the loading veil noticeEvent armed.
    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()

    -- Each park can outlive the run that entered the duty, so each step goes on
    -- only while that run is still at the duty step.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 5) then
        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    waitForSignal(bahamut.instance.outcomes.SimpleContentThm20001.winSignal)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 5) then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 5) or
        quest:advanceTo(player, 20, 'duty:won') ~= 'applied' then
        return
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, publicReturn.x, publicReturn.y, publicReturn.z, publicReturn.rot, bahamut.zone.WESTERN_THANALAN)
end

local acceptFromYayake = quest:offerStep('processEventYayakeStart', 'Thm200')

-- A lost duty keeps Prog 5, so the same trigger asks again for the next attempt.
local function vengeanceOnPush(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    local answer = quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    quest:enterContent(player, 'duty', dutyEntry)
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
            ['Illofii'] = quest:progressEvent('processEvent020'),

            onFinish =
            {
                ['processEvent020'] = quest:advanceOnFinish('illofii:briefed', 5),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Thm200_Vengeance_Trigger'] = { onPush = vengeanceOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 20 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Illofii'] = quest:progressEvent('processEvent030'),

            onFinish =
            {
                ['processEvent030'] = illofiiRewardOnFinish,
            },
        },
    },
}

return quest
