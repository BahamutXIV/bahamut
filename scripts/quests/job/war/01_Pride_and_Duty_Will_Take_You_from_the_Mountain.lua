-----------------------------------
-- Quest: Pride and Duty (Will Take You from the Mountain)
-- Quest ID: 111201
-- Quest Actor: War0j1
-- Seq 0: Neale sends the marauder to Curious Gorge in Western Thanalan; journal phase 0
-- Seq 10: the fight against four antling workers; journal phase 1
-- Seq 20: back to Curious Gorge for the Soul of the Warrior; journal phase 2
-- Seq 30: completed; journal phase 3
-----------------------------------

local quest = Quest:new(bahamut.quest.job.warrior.PRIDE_AND_DUTY_WILL_TAKE_YOU_FROM_THE_MOUNTAIN,
    'Quest/SimpleQuestBattle/QuestDirectorWar0j101')

-- Experience, the Hymn and completion are one native transaction.
quest.settlement = 'native'

quest.rewards =
{
    -- war_quest_update3.pcapng in xivl-captures:sources/pcap-1.23b/manifest.yaml.
    ['completion:event'] =
    {
        exp = 2661,
        items = { { itemId = bahamut.item.THE_KEEPERS_HYMN, quantity = 1 } },
    },
    -- Native settlement cannot pay a command, so the turn-in learns this one first.
    -- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
    ['command:learned'] = { commands = { bahamut.action.VENGEANCE } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and quest:meetsLevelRequirement(player)
end

-- The duty sends the objectives line itself. True here would send it again after the journal line.
quest.canCompleteQuest = function()
    return false
end

local contentName = 'SimpleContentWar0j101'

quest.contentAreas =
{
    antlings =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'War0j101',
        content = contentName,
        contentZoneId = bahamut.zone.WESTERN_THANALAN,
        from = 'currentArea',
        -- The journal text admits four in total.
        maxPartySize = 4,
    },
}

-- The captured win return (war_quest_update2.pcapng). CALIBRATION: also the entry position.
local dutyPost = { x = -1089.020, y = 56.660, z = 41.010, rot = 0 }

-- CALIBRATION: the captured gaps after the notice and before teardown, rounded to whole seconds.
local objectiveDelaySeconds = 7
local teardownDelaySeconds = 3

local journalByProg = { [0] = 0, [10] = 1, [20] = 2, [30] = 3 }
quest.journalByProg = journalByProg

local markers = bahamut.journalMarker.prideAndDutyWillTakeYouFromTheMountain

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.CURIOUS_GORGE, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.NEALE,
        },

        markers = { markers.GORGE },
    },

    [1] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'War0j1_Battle_Entry' },
            bahamut.enpcClass.CURIOUS_GORGE,
            bahamut.enpcClass.NEALE,
        },

        markers = { markers.DUTY_ENTRY },
    },

    [2] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.CURIOUS_GORGE, icon = bahamut.questIcon.PLATE },
            bahamut.enpcClass.NEALE,
        },

        markers = { markers.GORGE_REPORT },
    },

    [3] = {},
}

local function inDuty(player)
    local area = player:getPrivateArea()
    return area ~= nil and area.name == contentName
end

-- Owner ruling: only the starter is credited. War0j1 has no aftermath scene.
quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(quest.questId)
    if activeQuest == nil then
        -- A party member without the quest shares the director but not the credit.
        player:endEvent()
        return
    end

    -- questBaseRewardSeting lifts the loading veil noticeEvent armed.
    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()
    -- A helper who holds the quest owns no content area and waits for no win.
    if not player:ownsContentArea() or not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    waitForSignal(bahamut.instance.outcomes.SimpleContentWar0j101.winSignal)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    -- Captured: noticeEvent stays open until the teardown.
    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')

    wait(objectiveDelaySeconds)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) or not inDuty(player) then
        player:endEvent()
        return
    end

    -- Captured order: the toast, its log line, then the journal line.
    player:sendUserData('attention', getWorldMaster(), '', bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE,
        quest.questId)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE,
        bahamut.messageType.SYSTEM, quest.questId)

    -- Prog cannot move in a slice that parks again, so the journal line waits for teardown.
    wait(teardownDelaySeconds)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) or not inDuty(player) or
        quest:advanceTo(player, 20, 'antlings:defeated') ~= 'applied' then
        player:endEvent()
        return
    end

    -- INFERRED from the Black Mage, Paladin, Monk and Dragoon wins. No Warrior capture settles it.
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, dutyPost.x, dutyPost.y, dutyPost.z, dutyPost.rot,
        bahamut.zone.WESTERN_THANALAN)
end

-- Event names: xivl-client-scripts:lua/registry.json (War0j1).
local nealeOfferOnTrigger = quest:offerStep('processEventStart', 'War0j1')

local gorgeBriefingOnTrigger = quest:sceneStep('processEventCurious', 10, 'gorge:briefed')

-- CALIBRATION: the retail refusal text is unknown.
local entrantRefusals =
{
    partyTooLarge = 'Your party is too large to enter this duty together.',
    memberNotReady = 'A party member is not ready to enter this duty.',
}

-- A failed fight keeps Prog 10, so the same push opens the next attempt.
local function dutyEntryOnPush(player, npc, activeQuest)
    -- The party is checked before the prompt so a refusal costs no answer.
    local entrants, refusal = quest:getContentEntrants(player, 'antlings')
    if entrants == nil then
        player:sendMessage(bahamut.messageType.SYSTEM, '',
            entrantRefusals[refusal] or entrantRefusals.memberNotReady)
        player:endEvent()
        return
    end

    local progFrom = quest:getProg(player)
    local answer = quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer == 1 and bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        quest:enterContent(player, 'antlings', dutyPost, entrants)
    end
end

-- Native settlement takes neither key items nor commands, so both are granted
-- before it. Each grant skips a held reward, so an interrupted turn-in repeats safely.
local function gorgeReportOnTrigger(player, npc, activeQuest)
    -- The run and its progress are taken before the wait, so an abandon and
    -- re-add while a scene is open cannot settle the new run.
    local owned = player:getQuest(quest.questId)
    local progFrom = quest:getProg(player)

    -- CALIBRATION: the trigger for this refusal scene is inferred from its text.
    if not quest:meetsLevelRequirement(player) then
        quest:delegate(player, activeQuest, 'processEventChuui2')
        player:endEvent()
        return
    end

    -- Room for the whole reward is checked before any scene.
    if bahamut.questReward.check(player,
            {
                items = quest.rewards['completion:event'].items,
                keyItems = { bahamut.item.SOUL_OF_THE_WARRIOR },
            }) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    -- Scene order and arguments: war_quest_update3.pcapng.
    quest:delegate(player, activeQuest, 'processEventClear')
    quest:delegate(player, activeQuest, 'processEventJob', bahamut.item.SOUL_OF_THE_WARRIOR)
    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 7, 9, 10)
    player:endEvent()

    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or
        not quest:meetsLevelRequirement(player) or
        not bahamut.questItems.giveRewardKeyItem(player, bahamut.item.SOUL_OF_THE_WARRIOR) then
        return
    end

    for _, commandId in ipairs(quest.rewards['command:learned'].commands) do
        player:learnCommand(commandId)
    end

    quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = progFrom, to = 30 },
            journal = { phase = journalByProg[30] },
            cause = 'coroutineComplete',
            complete = true,
        }, owned)
end

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Neale'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = nealeOfferOnTrigger,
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

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Neale'] = quest:progressEvent('processEventStartAfter'),
        },

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Curious_Gorge'] = { onTrigger = gorgeBriefingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Neale'] = quest:progressEvent('processEventStartAfter'),
        },

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Curious_Gorge'] = quest:progressEvent('processEventCuriousAfter'),
            ['War0j1_Battle_Entry'] = { onPush = dutyEntryOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Neale'] = quest:progressEvent('processEventStartAfter'),
        },

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Curious_Gorge'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = gorgeReportOnTrigger,
            },
        },
    },
}

return quest
