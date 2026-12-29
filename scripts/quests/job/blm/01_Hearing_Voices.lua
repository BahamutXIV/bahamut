-----------------------------------
-- Quest: Hearing Voices
-- Quest ID: 111261
-- Quest Actor: Blm0j1
-- Seq 0: Yayake sends the thaumaturge after guano gnats; journal phase 0
-- Seq 10: back to Yayake for the Soul of the Black Mage; journal phase 1
-- Seq 20: completed; journal phase 2
-----------------------------------

local quest = Quest:new(bahamut.quest.job.blackMage.HEARING_VOICES,
    'Quest/SimpleQuestBattle/QuestDirectorBlm0j101')

-- Experience, the Hymn and completion are one native transaction.
quest.settlement = 'native'

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 2661,
        items = { { itemId = bahamut.item.THE_KEEPERS_HYMN, quantity = 1 } },
    },
    -- Native settlement cannot pay a command, so the turn-in learns this one first.
    -- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
    ['command:learned'] = { commands = { bahamut.action.CONVERT } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function()
    return false
end

local contentName = 'SimpleContentBlm0j101'

quest.contentAreas =
{
    gnats =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Blm0j101',
        content = contentName,
        contentZoneId = bahamut.zone.WESTERN_THANALAN,
        from = 'currentArea',
        -- The journal text admits four in total.
        maxPartySize = 4,
    },
}

-- The entry is the marker position. CALIBRATION: the height and the rotation, which faces the gnats.
local dutyPost = { x = -828.540, y = 120.150, z = -59.150, rot = -2.356 }

-- The gap from the objectives line to the scene is read from video, rounded to whole seconds.
local sceneDelaySeconds = 5

local journalByProg = { [0] = 0, [10] = 1, [20] = 2 }
quest.journalByProg = journalByProg

local markers = bahamut.journalMarker.hearingVoices

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Blm0j1_Battle_Entry' },
            bahamut.enpcClass.YAYAKE,
            bahamut.enpcClass.LALAI,
            bahamut.enpcClass.KAZAGG_CHAH,
            bahamut.enpcClass.DOZOL_MELOC,
            bahamut.enpcClass.DA_ZA,
        },

        markers = { markers.DUTY_ENTRY },
    },

    [1] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.YAYAKE, icon = bahamut.questIcon.PLATE },
            bahamut.enpcClass.LALAI,
            bahamut.enpcClass.KAZAGG_CHAH,
            bahamut.enpcClass.DOZOL_MELOC,
            bahamut.enpcClass.DA_ZA,
        },

        markers = { markers.YAYAKE },
    },

    [2] = {},
}

-- The gem is this quest's proof. It does not outlive the run (inferred).
local function removeGem(player)
    bahamut.questItems.removeKeyItems(player, { bahamut.item.GEM_OF_SHATOTTO })
end

quest.onAbandonQuest = removeGem
quest.onCompleteQuest = removeGem

local function inDuty(player)
    local area = player:getPrivateArea()
    return area ~= nil and area.name == contentName
end

-- Captured order: the toast, then its log line.
-- war_quest_update2.pcapng in xivl-captures:sources/pcap-1.23b/manifest.yaml.
local function announceObjectives(player)
    player:sendUserData('attention', getWorldMaster(), '', bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE,
        bahamut.messageType.SYSTEM, quest.questId)
end

-- Owner ruling: only the starter is credited.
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
    if not player:ownsContentArea() or not bahamut.quest.isSameRun(quest, player, activeQuest, 0) then
        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    waitForSignal(bahamut.instance.outcomes.SimpleContentBlm0j101.winSignal)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 0) or not inDuty(player) then
        return
    end

    announceObjectives(player)
    wait(sceneDelaySeconds)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 0) or not inDuty(player) then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    -- The scene itself announces the gem.
    quest:delegate(player, activeQuest, 'processEvent010')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 0) or not inDuty(player) then
        player:endEvent()
        return
    end

    -- Added silently. A full key item package never blocks the win.
    bahamut.questItems.holdKeyItem(player, bahamut.item.GEM_OF_SHATOTTO)
    if quest:advanceTo(player, 10, 'gnats:defeated') ~= 'applied' then
        player:endEvent()
        return
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, dutyPost.x, dutyPost.y, dutyPost.z, dutyPost.rot,
        bahamut.zone.WESTERN_THANALAN)
end

-- Event names: xivl-client-scripts:lua/registry.json (Blm0j1). No extra argument:
-- only 0 opens a second question, and nothing shows when retail sends it.
local yayakeOfferOnTrigger = quest:offerStep('processEventYayakeStart', 'Blm0j1')

-- CALIBRATION: the retail refusal text is unknown.
local entrantRefusals =
{
    partyTooLarge = 'Your party is too large to enter this duty together.',
    memberNotReady = 'A party member is not ready to enter this duty.',
}

-- A failed fight keeps Prog 0, so the same push opens the next attempt.
local function dutyEntryOnPush(player, npc, activeQuest)
    -- The party is checked before the prompt so a refusal costs no answer.
    local entrants, refusal = quest:getContentEntrants(player, 'gnats')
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
        quest:enterContent(player, 'gnats', dutyPost, entrants)
    end
end

-- Native settlement takes neither key items nor commands, so both are granted
-- before it. Each grant skips a held reward, so an interrupted turn-in repeats safely.
local function yayakeReportOnTrigger(player, npc, activeQuest)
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
                keyItems = { bahamut.item.SOUL_OF_THE_BLACK_MAGE },
            }) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    quest:delegate(player, activeQuest, 'processEvent020')
    -- The clear scene opens the soul and Convert windows itself.
    quest:delegate(player, activeQuest, 'processEventClear', bahamut.item.SOUL_OF_THE_BLACK_MAGE)
    -- CALIBRATION: inferred from the reward window on video and the Warrior capture's arguments.
    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 7, 9, 10)
    player:endEvent()

    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or
        not quest:meetsLevelRequirement(player) or
        not bahamut.questItems.giveRewardKeyItem(player, bahamut.item.SOUL_OF_THE_BLACK_MAGE) then
        return
    end

    for _, commandId in ipairs(quest.rewards['command:learned'].commands) do
        player:learnCommand(commandId)
    end

    quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = progFrom, to = 20 },
            journal = { phase = journalByProg[20] },
            cause = 'coroutineComplete',
            complete = true,
        }, owned)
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
                onTrigger = yayakeOfferOnTrigger,
            },
        },
    },
}

quest.sections =
{
    -- Below the Thaumaturge offers, whose marker this reminder would otherwise hide.
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Yayake'] = quest:progressEvent('processEventYayake000Follow'),
        },
    },

    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Lalai'] = quest:progressEvent('processEventLalai000Follow'),
        },

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Kazagg_Chah'] = quest:progressEvent('processEventKazaggchah000Follow'),
            ['Dozol_Meloc'] = quest:progressEvent('processEventDozolmeloc000Follow'),
            ['269th_Order_Mendicant_Da_Za'] = quest:progressEvent('processEventDaza000Follow'),
            ['Blm0j1_Battle_Entry'] = { onPush = dutyEntryOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Yayake'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = yayakeReportOnTrigger,
            },
            ['Lalai'] = quest:progressEvent('processEventLalai010Follow'),
        },

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Kazagg_Chah'] = quest:progressEvent('processEventKazaggchah010Follow'),
            ['Dozol_Meloc'] = quest:progressEvent('processEventDozolmeloc010Follow'),
            ['269th_Order_Mendicant_Da_Za'] = quest:progressEvent('processEventDaza010Follow'),
        },
    },
}

return quest
