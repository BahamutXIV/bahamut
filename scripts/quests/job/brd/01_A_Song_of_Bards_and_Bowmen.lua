-----------------------------------
-- Quest: A Song of Bards and Bowmen
-- Quest ID: 111301
-- Quest Actor: Brd0j1
-- Seq 0: Georjeaux sends the archer to Jehantel in South Shroud; journal phase 0
-- Seq 10: on to the moogle Pukno Poki; journal phase 1
-- Seq 20: the fight against four Qiqirn shirrers; journal phase 2
-- Seq 30: back to Jehantel for the Soul of the Bard; journal phase 3
-- Seq 40: completed; journal phase 4
-----------------------------------

local quest = Quest:new(bahamut.quest.job.bard.A_SONG_OF_BARDS_AND_BOWMEN,
    'Quest/SimpleQuestBattle/QuestDirectorBrd0j101')

-- Experience, the Hymn and completion are one native transaction.
quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv
    ['completion:event'] =
    {
        exp = 2661,
        items = { { itemId = bahamut.item.THE_KEEPERS_HYMN, quantity = 1 } },
    },
    -- Native settlement cannot pay a command, so the turn-in learns this one first.
    -- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
    ['command:learned'] = { commands = { bahamut.action.BALLAD_OF_MAGI } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and quest:meetsLevelRequirement(player)
end

-- The duty sends the objectives line itself. True here would send it again after the journal line.
quest.canCompleteQuest = function()
    return false
end

local contentName = 'SimpleContentBrd0j101'

quest.contentAreas =
{
    shirrers =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Brd0j101',
        content = contentName,
        contentZoneId = bahamut.zone.SOUTH_SHROUD,
        from = 'currentArea',
        -- The journal text admits four in total.
        maxPartySize = 4,
    },
}

-- CALIBRATION: the entry position, and the landing 12 units north of it, outside the push circle.
local entryPost = { x = 1540.310, y = 0.070, z = 1018.760, rot = 2.14 }
local dutyPost = { x = 1540.310, y = 0.210, z = 1006.760, rot = 0 }

-- CALIBRATION: the Warrior capture's gaps after the notice and before teardown.
local objectiveDelaySeconds = 7
local teardownDelaySeconds = 3

local journalByProg = { [0] = 0, [10] = 1, [20] = 2, [30] = 3, [40] = 4 }
quest.journalByProg = journalByProg

local markers = bahamut.journalMarker.aSongOfBardsAndBowmen

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.JEHANTEL, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.GEORJEAUX,
        },

        markers = { markers.JEHANTEL },
    },

    [1] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.PUKNO_POKI, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.JEHANTEL,
            bahamut.enpcClass.GEORJEAUX,
        },

        markers = { markers.PUKNO_POKI },
    },

    [2] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Brd0j1_Battle_Entry' },
            bahamut.enpcClass.PUKNO_POKI,
            bahamut.enpcClass.GEORJEAUX,
        },

        markers = { markers.DUTY_ENTRY },
    },

    [3] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.JEHANTEL, icon = bahamut.questIcon.PLATE },
            bahamut.enpcClass.GEORJEAUX,
        },

        markers = { markers.JEHANTEL_REPORT },
    },

    [4] = {},
}

local function removeCharm(player)
    bahamut.questItems.removeKeyItems(player, { bahamut.item.PUKNO_POKIS_CHARM })
end

quest.onAbandonQuest = removeCharm
quest.onCompleteQuest = removeCharm

local function inDuty(player)
    local area = player:getPrivateArea()
    return area ~= nil and area.name == contentName
end

-- Owner ruling: only the starter is credited. Brd0j1 has no aftermath scene.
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
    if not player:ownsContentArea() or not bahamut.quest.isSameRun(quest, player, activeQuest, 20) then
        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    waitForSignal(bahamut.instance.outcomes.SimpleContentBrd0j101.winSignal)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 20) then
        return
    end

    -- noticeEvent stays open until the teardown, as the Warrior capture shows.
    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')

    wait(objectiveDelaySeconds)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 20) or not inDuty(player) then
        player:endEvent()
        return
    end

    -- The toast, its log line, then the charm and journal lines.
    player:sendUserData('attention', getWorldMaster(), '', bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE,
        quest.questId)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE,
        bahamut.messageType.SYSTEM, quest.questId)

    -- Prog cannot move in a slice that parks again, so the journal line waits for teardown.
    wait(teardownDelaySeconds)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 20) or not inDuty(player) then
        player:endEvent()
        return
    end

    -- INFERRED timing. A full key item package never blocks the win.
    bahamut.questItems.giveKeyItem(player, bahamut.item.PUKNO_POKIS_CHARM)
    if quest:advanceTo(player, 30, 'shirrers:defeated') ~= 'applied' then
        player:endEvent()
        return
    end

    -- INFERRED from the sibling job duty wins. Nothing of this quest was captured.
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, dutyPost.x, dutyPost.y, dutyPost.z, dutyPost.rot,
        bahamut.zone.SOUTH_SHROUD)
end

-- Event names: xivl-client-scripts:lua/registry.json (Brd0j1).
-- CALIBRATION: the offer's greeting argument is omitted, and the two refusal hints are unused.
local georjeauxOfferOnTrigger = quest:offerStep('processEventGEORJEAUXStart', 'Brd0j1')

local jehantelBriefingOnTrigger = quest:sceneStep('processEvent000', 10, 'jehantel:briefed')

local puknoBriefingOnTrigger = quest:sceneStep('processEvent005', 20, 'pukno:briefed')

-- CALIBRATION: the retail refusal text is unknown.
local entrantRefusals =
{
    partyTooLarge = 'Your party is too large to enter this duty together.',
    memberNotReady = 'A party member is not ready to enter this duty.',
}

-- A failed fight keeps Prog 20, so the same push opens the next attempt.
local function dutyEntryOnPush(player, npc, activeQuest)
    -- The party is checked before the prompt so a refusal costs no answer.
    local entrants, refusal = quest:getContentEntrants(player, 'shirrers')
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
        quest:enterContent(player, 'shirrers', entryPost, entrants)
    end
end

-- Native settlement takes neither key items nor commands, so both are granted
-- before it. Each grant skips a held reward, so an interrupted turn-in repeats safely.
local function jehantelReportOnTrigger(player, npc, activeQuest)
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
                keyItems = { bahamut.item.SOUL_OF_THE_BARD },
            }) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    -- INFERRED order and arguments, from the captured Warrior turn-in.
    quest:delegate(player, activeQuest, 'processEvent015')
    quest:delegate(player, activeQuest, 'processEventJob', bahamut.item.SOUL_OF_THE_BARD)
    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 7, 9, 10)
    player:endEvent()

    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or
        not quest:meetsLevelRequirement(player) then
        return
    end

    -- INFERRED from the sibling job videos: the action is learned before the soul.
    for _, commandId in ipairs(quest.rewards['command:learned'].commands) do
        player:learnCommand(commandId)
    end

    if not bahamut.questItems.giveRewardKeyItem(player, bahamut.item.SOUL_OF_THE_BARD) then
        return
    end

    quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = progFrom, to = 40 },
            journal = { phase = journalByProg[40] },
            cause = 'coroutineComplete',
            complete = true,
        }, owned)
end

quest.offers =
{
    {
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Georjeaux'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = georjeauxOfferOnTrigger,
            },
        },
    },
}

local georjeauxReminder =
{
    ['Georjeaux'] = quest:progressEvent('processEvent000_GEORJEAUX'),
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.GRIDANIA_206] = georjeauxReminder,

        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Jehantel'] = { onTrigger = jehantelBriefingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.GRIDANIA_206] = georjeauxReminder,

        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Jehantel'] = quest:progressEvent('processEvent005_JEHANTEL'),
            ['Pukno_Poki'] = { onTrigger = puknoBriefingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.GRIDANIA_206] = georjeauxReminder,

        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Pukno_Poki'] = quest:progressEvent('processEvent010_PUKNOPOKI'),
            ['Brd0j1_Battle_Entry'] = { onPush = dutyEntryOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.GRIDANIA_206] = georjeauxReminder,

        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Jehantel'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = jehantelReportOnTrigger,
            },
        },
    },
}

return quest
