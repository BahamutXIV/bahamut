-----------------------------------
-- Quest: Breaking the Seals
-- Quest ID: 111601
-- Quest Actor: Com0g1
-- Wiki: https://bahamut.miraheze.org/wiki/Breaking_the_Seals
-- Seq 0: Fulke sends the recruit to Ailith at Quarrymill; journal phase 0
-- Seq 10: the trigger southwest of Quarrymill opens Urianger's trial against the
--         drake familiar; Papalymo plays inside the COM0G110 aftermath; journal phase 1
-- Seq 20: back to Ailith for her oath; journal phase 2
-- Seq 30: Ailith's Oath to Fulke in the Adders' Nest; journal phase 3
-- Seq 40: completed; journal phase 4
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.twinAdder.BREAKING_THE_SEALS, 'Quest/SimpleQuestBattle/QuestDirectorCom0g101')

-- Completion takes the Oath, pays and completes in one native transaction.
quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (row for client_quest_id 111601).
    ['completion:event'] =
    {
        exp = 1541,
        consume = { { itemId = bahamut.item.AILITHS_OATH, quantity = 1, package = bahamut.inventoryLocation.KEYITEMS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        -- Calibration, not retail: a member of another company is not offered the Twin Adder's first quest.
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.TWIN_ADDER)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 40
end

quest.contentAreas =
{
    familiar =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Com0g101',
        content = 'SimpleContentCom0g101',
        contentZoneId = bahamut.zone.SOUTH_SHROUD,
        from = 'currentArea',
        -- The trial seats the leader and two members.
        maxPartySize = 3,
    },
}

-- The trial lands on the trigger's spot and returns there; the content script
-- places the familiar ahead of it. Urianger himself appears only in the
-- COM0G105 cutscene (processEventUrianger).
local uriangerPost = { x = 1195.693, y = 0.076, z = 1090.484, rot = 1.428 }

local journalByProg = { [0] = 0, [10] = 1, [20] = 2, [30] = 3, [40] = 4 }
quest.journalByProg = journalByProg

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.AILITH, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE,
        },

        markers = { bahamut.journalMarker.breakingTheSeals.AILITH },
    },

    [1] =
    {
        enpcs =
        {
            -- The push circle is the class's shared radius 6 (calibration, not retail).
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0g1_Urianger_Trigger' },
            bahamut.enpcClass.AILITH,
            bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE,
        },

        markers = { bahamut.journalMarker.breakingTheSeals.URIANGER },
    },

    [2] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.AILITH, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE,
        },

        markers = { bahamut.journalMarker.breakingTheSeals.AILITH },
    },

    [3] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE, icon = bahamut.questIcon.PLATE },
            bahamut.enpcClass.AILITH,
        },

        -- Marker 11160003 is filed once, under its Com0g2 name.
        markers = { bahamut.journalMarker.whyDidItHaveToBeSnakes.FULKE },
    },

    [4] = {},
}

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.grandCompany.twinAdder.BREAKING_THE_SEALS)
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

    waitForSignal(bahamut.instance.outcomes.SimpleContentCom0g101.winSignal)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    -- Calibration, not retail: the aftermath argument is unidentified.
    -- xivl-decomp:docs/event/grand-company-mission-bytecode.md (Familiar entry and aftermath).
    quest:delegate(player, activeQuest, 'processEventUriangerMore', 0)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) or
        quest:advanceTo(player, 20, 'familiar:defeated') ~= 'applied' then
        return
    end

    -- The native toast waits for Prog 40, but retail shows it after the unbind line
    -- (M9jRCyP7eTA 00:55, hc_qoYeyHb4 09:52).
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    attentionMessage(player, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, uriangerPost.x, uriangerPost.y, uriangerPost.z, uriangerPost.rot, bahamut.zone.SOUTH_SHROUD)
end

-- Event names: xivl-client-scripts:lua/registry.json (Com0g1 entries).
local fulkeOfferOnTrigger = quest:offerStep('processEventStart', 'Com0g1')

-- Each talk below acts only for the run and progress that opened its scene.
local ailithBriefingOnTrigger = quest:sceneStep('processEventAilithShiren', 10, 'ailith:briefed')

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
    quest:delegate(player, activeQuest, 'processEventUrianger', false)
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    quest:enterContent(player, 'familiar', uriangerPost, entrants)
end

-- The step waits on the Oath, so a full key item package retries on the next talk.
local function ailithOathOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEventAilith')
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    if bahamut.questItems.giveKeyItem(player, bahamut.item.AILITHS_OATH) then
        quest:advanceTo(player, 30, 'oath:granted')
    end
end

local function ailithReminderOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEventAilithFree')
    player:endEvent()
    if bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        bahamut.questItems.giveKeyItem(player, bahamut.item.AILITHS_OATH)
    end
end

local function fulkeClearOnTrigger(player, npc, activeQuest)
    if not bahamut.questItems.has(player, bahamut.item.AILITHS_OATH) then
        quest:delegate(player, activeQuest, 'processEventStartAfter')
        player:endEvent()
        return
    end

    -- The run and its progress are taken before the wait, so an abandon and
    -- re-add while Clear is open cannot settle the new run.
    local owned = player:getQuest(bahamut.quest.grandCompany.twinAdder.BREAKING_THE_SEALS)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEventClear')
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
        [bahamut.zone.ADDERS_NEST] =
        {
            ['Serpent_Fulke'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = fulkeOfferOnTrigger,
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

        [bahamut.zone.ADDERS_NEST] =
        {
            ['Serpent_Fulke'] = quest:progressEvent('processEventStartAfter'),
        },

        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Gc_1001628'] = { onTrigger = ailithBriefingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.ADDERS_NEST] =
        {
            ['Serpent_Fulke'] = quest:progressEvent('processEventStartAfter'),
        },

        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Gc_1001628'] = quest:progressEvent('processEventAilithShirenFree'),
            ['Com0g1_Urianger_Trigger'] = { onPush = uriangerTriggerOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.ADDERS_NEST] =
        {
            ['Serpent_Fulke'] = quest:progressEvent('processEventStartAfter'),
        },

        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Gc_1001628'] = { onTrigger = ailithOathOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.ADDERS_NEST] =
        {
            ['Serpent_Fulke'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = fulkeClearOnTrigger,
            },
        },

        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Gc_1001628'] = { onTrigger = ailithReminderOnTrigger },
        },
    },
}

return quest
