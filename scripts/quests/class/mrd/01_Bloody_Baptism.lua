-----------------------------------
-- Quest: Bloody Baptism
-- Quest ID: 110100
-- Quest Actor: Exc200
-- Wiki: https://bahamut.miraheze.org/wiki/Bloody_Baptism
-- Seq 0: Nunuba's briefing in Limsa Lominsa
-- Seq 5: the Swiftperch Tower duty in Western La Noscea
-- Seq 20: Nunuba's report after the duty
-- Seq 30: Nunuba's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.class.marauder.BLOODY_BAPTISM, 'Quest/QuestDirectorExc20001')

quest.rewards =
{
    -- The guild linkpearl comes with the offer in retail; acceptance is no transition, so the briefing carries it.
    ['nunuba:briefed'] = { npcLinkshells = { bahamut.npcLinkshell.ASTALICIA } },
    -- 1.23b pays EXP, gil and the Iron Bill; guild marks are not part of this patch.
    ['completion:event'] = { exp = 1760, gil = 20000, items = { { itemId = bahamut.item.IRON_BILL } } },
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
    duty =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Exc20001',
        content = 'SimpleContentExc20001',
        contentZoneId = bahamut.zone.WESTERN_LA_NOSCEA,
        from = 'currentArea',
    },
}

-- The tower foot in Western La Noscea where the duty lands.
local dutyEntry = { x = -797.860, y = 45.000, z = -673.740, rot = 0.000 }

-- Nunuba's own spawn in Limsa Lominsa (sql/actor_spawn_locations.sql row 352), where the duty returns.
local nunubaPost = { x = -753.440, y = 8.190, z = 398.010, rot = 0.120 }

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NUNUBA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.bloodyBaptism.NUNUBA },
    },

    -- A lost duty is reopened by the same talk, so Nunuba stays reachable without a bubble.
    [5] =
    {
        enpcs = { bahamut.enpcClass.NUNUBA },
        markers = { bahamut.journalMarker.bloodyBaptism.OBJECTIVE },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NUNUBA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.bloodyBaptism.NUNUBA2 },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NUNUBA, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.bloodyBaptism.NUNUBA2 },
    },
}

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.class.marauder.BLOODY_BAPTISM)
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

    waitForSignal(bahamut.instance.outcomes.SimpleContentExc20001.winSignal)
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
    getWorldManager():changeZone(player, nil, 0, 15, nunubaPost.x, nunubaPost.y, nunubaPost.z, nunubaPost.rot, bahamut.zone.LIMSA_LOMINSA_230)
end

local waekbyrtOfferOnTrigger = quest:offerStep('processEventWaekbyrtStart', 'Exc200')

-- The briefing ends in a question and the duty follows a yes. A lost duty keeps Prog 5,
-- so the same talk asks again.
local function nunubaDutyOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    if quest:delegate(player, activeQuest, 'processEvent015') ~= 1 or
        not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        player:endEvent()
        return
    end

    -- The trailing false keeps the after-warp fade-in.
    quest:delegate(player, activeQuest, 'processEvent020', false)
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    if progFrom == 0 and quest:advanceTo(player, 5, 'nunuba:briefed') ~= 'applied' then
        return
    end

    quest:enterContent(player, 'duty', dutyEntry)
end

local function nunubaReportOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEvent030')
    quest:delegate(player, activeQuest, 'processEvent040')
    player:endEvent()
    if bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        quest:advanceTo(player, 30, 'nunuba:reported')
    end
end

local completeForNunuba = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 30 },
        journal = { phase = 30 },
        complete = true,
    })

local function nunubaRewardOnFinish(player, npc, activeQuest)
    -- The reward answers only while the player is again a Marauder of the offer
    -- level; a class change pauses the quest instead of paying the new active class.
    if not quest:meetsLevelRequirement(player) then
        return
    end

    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    if not quest:meetsLevelRequirement(player) then
        return
    end

    completeForNunuba(player, npc, activeQuest)
end

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Waekbyrt'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = waekbyrtOfferOnTrigger,
            },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0 or prog == 5
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Nunuba'] = { onTrigger = nunubaDutyOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Nunuba'] = { onTrigger = nunubaReportOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 30 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Nunuba'] = quest:progressEvent('processEvent050'),

            onFinish =
            {
                ['processEvent050'] = nunubaRewardOnFinish,
            },
        },
    },
}

return quest
