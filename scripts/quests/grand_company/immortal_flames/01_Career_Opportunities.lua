-----------------------------------
-- Quest: Career Opportunities
-- Quest ID: 111801
-- Quest Actor: Com0u1
-- Wiki: https://bahamut.miraheze.org/wiki/Career_Opportunities
-- Seq 0: Aubrey sends the recruit to Taylor at the ferry docks; journal phase 0
-- Seq 10: Urianger's trial against the anole familiar; journal phase 1
-- Seq 20: back to Taylor for his letter; journal phase 2
-- Seq 30: Taylor's Letter to Aubrey in the Hall of Flames; journal phase 3
-- Seq 40: completed; journal phase 4
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.immortalFlames.CAREER_OPPORTUNITIES, 'Quest/SimpleQuestBattle/QuestDirectorCom0u101')

-- Completion takes the Letter, pays and completes in one native transaction.
quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (row for client_quest_id 111801).
    ['completion:event'] =
    {
        exp = 1760,
        consume = { { itemId = bahamut.item.TAYLORS_LETTER, quantity = 1, package = bahamut.inventoryLocation.KEYITEMS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        -- Calibration, not retail: a member of another company is not offered the Immortal Flames' first quest.
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.IMMORTAL_FLAMES)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 40
end

quest.contentAreas =
{
    familiar =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Com0u101',
        content = 'SimpleContentCom0u101',
        contentZoneId = bahamut.zone.WESTERN_THANALAN,
        from = 'currentArea',
        -- The trial seats the leader and two members.
        maxPartySize = 3,
    },
}

-- The trial lands on the trigger's spot and returns there; the content script
-- places the familiar ahead of it. Urianger himself appears only in the
-- COM0U105 cutscene (processEvent_020).
local uriangerPost = { x = -1722.310, y = 56.414, z = 102.220, rot = -0.732 }

local journalByProg = { [0] = 0, [10] = 1, [20] = 2, [30] = 3, [40] = 4 }
quest.journalByProg = journalByProg

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.TAYLOR, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
        },

        markers = { bahamut.journalMarker.careerOpportunities.TAYLOR },
    },

    [1] =
    {
        enpcs =
        {
            -- The push circle is the class's shared radius 6 (calibration, not retail).
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0u1_Urianger_Trigger' },
            bahamut.enpcClass.TAYLOR,
            bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
        },

        markers = { bahamut.journalMarker.careerOpportunities.URIANGER },
    },

    [2] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.TAYLOR, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
        },

        markers = { bahamut.journalMarker.careerOpportunities.TAYLOR },
    },

    [3] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, icon = bahamut.questIcon.PLATE },
            bahamut.enpcClass.TAYLOR,
        },

        -- Marker 11170003 is filed once, under its Com0u2 name.
        markers = { bahamut.journalMarker.kindlingAFlame.AUBREY },
    },

    [4] = {},
}

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.grandCompany.immortalFlames.CAREER_OPPORTUNITIES)
    if activeQuest == nil then
        -- A party member without the quest shares the director but not the trial.
        player:endEvent()
        return
    end

    -- questBaseRewardSeting lifts the loading veil noticeEvent armed.
    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()

    -- Every park can outlive the run that entered the trial, so each step goes
    -- on only while that run is still live at the trial step.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    waitForSignal(bahamut.instance.outcomes.SimpleContentCom0u101.winSignal)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    -- Calibration, not retail: the aftermath argument is unidentified.
    -- xivl-decomp:docs/event/grand-company-mission-bytecode.md (Familiar entry and aftermath).
    quest:delegate(player, activeQuest, 'processEvent_030', 0)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) or
        quest:advanceTo(player, 20, 'familiar:defeated') ~= 'applied' then
        return
    end

    -- The native toast waits for Prog 40, but retail shows it after the aftermath (dngkKzaT2H8 11:22).
    attentionMessage(player, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, uriangerPost.x, uriangerPost.y, uriangerPost.z, uriangerPost.rot, bahamut.zone.WESTERN_THANALAN)
end

-- Event names: xivl-client-scripts:lua/registry.json (Com0u1 entries).
local aubreyOfferOnTrigger = quest:offerStep('processEventAUBREYStart', 'Com0u1')

-- Each talk below acts only for the run and progress that opened its scene.
local taylorBriefingOnTrigger = quest:sceneStep('processEvent_010', 10, 'taylor:briefed')

-- Calibration, not retail: the retail refusal text is unidentified.
local entrantRefusals =
{
    partyTooLarge = 'Your party is too large to enter this duty together.',
    memberNotReady = 'A party member is not ready to enter this duty.',
}

-- A failed trial keeps Prog 10, so the same push opens the next attempt.
local function uriangerTriggerOnPush(player, npc, activeQuest)
    -- The party is checked before the prompt so a refusal costs no answer.
    local entrants, refusal = quest:getContentEntrants(player, 'familiar')
    if entrants == nil then
        player:sendMessage(bahamut.messageType.SYSTEM, '',
            entrantRefusals[refusal] or entrantRefusals.memberNotReady)
        player:endEvent()
        return
    end

    local progFrom = quest:getProg(player)
    if quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 or
        not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        player:endEvent()
        return
    end

    -- The trailing false keeps the after-warp fade-in.
    -- xivl-decomp:docs/event/grand-company-mission-bytecode.md (Familiar entry and aftermath).
    quest:delegate(player, activeQuest, 'processEvent_020', false)
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    quest:enterContent(player, 'familiar', uriangerPost, entrants)
end

-- The step waits on the Letter, so a full key item package retries on the next talk.
local function taylorLetterOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEvent_040')
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    if bahamut.questItems.giveKeyItem(player, bahamut.item.TAYLORS_LETTER) then
        quest:advanceTo(player, 30, 'letter:granted')
    end
end

local function taylorReminderOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEvent_040_1')
    player:endEvent()
    if bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        bahamut.questItems.giveKeyItem(player, bahamut.item.TAYLORS_LETTER)
    end
end

local function aubreyReportOnTrigger(player, npc, activeQuest)
    if not bahamut.questItems.has(player, bahamut.item.TAYLORS_LETTER) then
        quest:delegate(player, activeQuest, 'processEvent_000')
        player:endEvent()
        return
    end

    -- The run and its progress are taken before the wait, so an abandon and
    -- re-add while the scene is open cannot settle the new run.
    local owned = player:getQuest(bahamut.quest.grandCompany.immortalFlames.CAREER_OPPORTUNITIES)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEvent_050')
    quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = progFrom, to = 40 },
            journal = { phase = journalByProg[40] },
            cause = 'coroutineComplete',
            complete = true,
        }, owned)
    player:endEvent()
end

quest.offers =
{
    {
        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Aubrey'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = aubreyOfferOnTrigger,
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

        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Aubrey'] = quest:progressEvent('processEvent_000'),
        },

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Taylor'] = { onTrigger = taylorBriefingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Aubrey'] = quest:progressEvent('processEvent_000'),
        },

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Taylor'] = quest:progressEvent('processEvent_010_1'),
            ['Com0u1_Urianger_Trigger'] = { onPush = uriangerTriggerOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Aubrey'] = quest:progressEvent('processEvent_000'),
        },

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Taylor'] = { onTrigger = taylorLetterOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Aubrey'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = aubreyReportOnTrigger,
            },
        },

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Taylor'] = { onTrigger = taylorReminderOnTrigger },
        },
    },
}

return quest
