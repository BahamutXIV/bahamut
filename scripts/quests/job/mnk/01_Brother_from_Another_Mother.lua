-----------------------------------
-- Quest: Brother from Another Mother
-- Quest ID: 111221
-- Quest Actor: Mnk0j1
-- Seq 0: Gagaruna sends the pugilist to Erik; journal phase 0
-- Seq 10: the fight against three runagate imps; journal phase 1
-- Seq 20: completed inside the duty; journal phase 2
-----------------------------------

local quest = Quest:new(bahamut.quest.job.monk.BROTHER_FROM_ANOTHER_MOTHER,
    'Quest/SimpleQuestBattle/QuestDirectorMnk0j101')

-- Experience, the Hymn and completion are one native transaction.
quest.settlement = 'native'

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 2661,
        items = { { itemId = bahamut.item.THE_KEEPERS_HYMN, quantity = 1 } },
    },
    -- Native settlement cannot pay a command, so the win learns this one first.
    -- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
    ['command:learned'] = { commands = { bahamut.action.SHOULDER_TACKLE } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and quest:meetsLevelRequirement(player)
end

-- The duty sends the objectives line itself. True here would send it from the Erik step.
quest.canCompleteQuest = function()
    return false
end

local contentName = 'SimpleContentMnk0j101'

quest.contentAreas =
{
    imps =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Mnk0j101',
        content = contentName,
        contentZoneId = bahamut.zone.EASTERN_THANALAN,
        from = 'currentArea',
        -- The journal text admits four in total.
        maxPartySize = 4,
    },
}

-- The player position in the duty's scene. CALIBRATION: its use as the entry.
local dutyEntry = { x = 1281.230, y = 256.668, z = -170.937, rot = 0 }
-- CALIBRATION: the return after the win, clear of the entry circle and the field enemies.
local dutyExit = { x = 1283.360, y = 256.630, z = -127.500, rot = 3.142 }

-- CALIBRATION: the pause from the objectives line to the closing scene.
local sceneDelaySeconds = 5

local journalByProg = { [0] = 0, [10] = 1, [20] = 2 }
quest.journalByProg = journalByProg

local markers = bahamut.journalMarker.brotherFromAnotherMother

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ERIK, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.GAGARUNA,
        },

        markers = { markers.ERIK },
    },

    [1] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Mnk0j1_Battle_Entry' },
            bahamut.enpcClass.ERIK,
            bahamut.enpcClass.GAGARUNA,
        },

        markers = { markers.DUTY_ENTRY },
    },

    [2] = {},
}

local function inDuty(player)
    local area = player:getPrivateArea()
    return area ~= nil and area.name == contentName
end

local function hasRewardRoom(player)
    return bahamut.questReward.check(player,
        {
            items = quest.rewards['completion:event'].items,
            keyItems = { bahamut.item.SOUL_OF_THE_MONK },
        }) == bahamut.invError.SUCCESS
end

-- Leaves the duty, paid or not. Unpaid leaves Prog 10 for another attempt.
local function endDuty(player)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, dutyExit.x, dutyExit.y, dutyExit.z, dutyExit.rot,
        bahamut.zone.EASTERN_THANALAN)
end

-- Every grant skips a held reward, so a refight after an interruption pays nothing twice.
-- Native settlement takes neither key items, commands nor linkshells, so they come first.
local function payReward(player, activeQuest)
    for _, commandId in ipairs(quest.rewards['command:learned'].commands) do
        player:learnCommand(commandId)
    end

    if not bahamut.questItems.giveRewardKeyItem(player, bahamut.item.SOUL_OF_THE_MONK) then
        return
    end

    player:grantNpcLinkshell(bahamut.npcLinkshell.PROFESSOR_ERIK)
    quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = 10, to = 20 },
            journal = { phase = journalByProg[20] },
            cause = 'coroutineComplete',
            complete = true,
        }, activeQuest)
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
    if not player:ownsContentArea() or not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    waitForSignal(bahamut.instance.outcomes.SimpleContentMnk0j101.winSignal)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) or not inDuty(player) then
        return
    end

    -- INFERRED from the Black Mage order: the toast and its log line lead the closing scene.
    player:sendUserData('attention', getWorldMaster(), '', bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE,
        quest.questId)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE,
        bahamut.messageType.SYSTEM, quest.questId)
    -- CALIBRATION: a starter downed while a helper won is raised for the scene.
    if player:isDead() then
        player:raise()
    end

    wait(sceneDelaySeconds)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) or not inDuty(player) then
        return
    end

    -- The notice stays open until the teardown, which the duty's win deadline respects.
    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')

    local function stillWon()
        return bahamut.quest.isSameRun(quest, player, activeQuest, 10) and inDuty(player)
    end

    if not stillWon() then
        player:endEvent()
        return
    end

    if not quest:meetsLevelRequirement(player) or not hasRewardRoom(player) then
        player:endEvent()
        endDuty(player)
        return
    end

    -- Event names: xivl-client-scripts:lua/registry.json (Mnk0j1). Scene order is inferred
    -- from their numbering.
    local scenes =
    {
        { 'processEvent010' },
        { 'processEvent010_2_system', bahamut.item.SOUL_OF_THE_MONK },
        { 'processEvent010_3_system' },
    }
    for _, scene in ipairs(scenes) do
        quest:delegate(player, activeQuest, unpack(scene))
        if not stillWon() then
            player:endEvent()
            return
        end
    end

    -- Payment and teardown share one slice: a tick between them would fail the finished quest.
    -- The notice closes first, since a refused settlement drops the rest of the slice and
    -- only a closed notice lets the duty's win deadline bring the player out.
    player:endEvent()
    if quest:meetsLevelRequirement(player) and hasRewardRoom(player) then
        payReward(player, activeQuest)
    end

    endDuty(player)
end

-- Event names: xivl-client-scripts:lua/registry.json (Mnk0j1). No extra argument:
-- only Lua true changes the greeting, and nothing shows when retail sends it.
local gagarunaOfferOnTrigger = quest:offerStep('processEventGAGARUNAStart', 'Mnk0j1')

local erikBriefingOnTrigger = quest:sceneStep('processEvent005', 10, 'erik:briefed')

-- CALIBRATION: the retail refusal text is unknown.
local entrantRefusals =
{
    partyTooLarge = 'Your party is too large to enter this duty together.',
    memberNotReady = 'A party member is not ready to enter this duty.',
}

-- A failed fight keeps Prog 10, so the same push opens the next attempt.
local function dutyEntryOnPush(player, npc, activeQuest)
    -- CALIBRATION: the trigger for this refusal scene is inferred from its text.
    if not quest:meetsLevelRequirement(player) then
        quest:delegate(player, activeQuest, 'processEventChuui2')
        player:endEvent()
        return
    end

    if not hasRewardRoom(player) then
        player:endEvent()
        return
    end

    -- The party is checked before the prompt so a refusal costs no answer.
    local entrants, refusal = quest:getContentEntrants(player, 'imps')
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
        quest:enterContent(player, 'imps', dutyEntry, entrants)
    end
end

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.ULDAH] =
        {
            ['Gagaruna'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = gagarunaOfferOnTrigger,
            },
        },
    },
}

quest.sections =
{
    -- Below his Pugilist and Lancer steps, which would otherwise tie with this reminder.
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0 or prog == 10
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gagaruna'] = quest:progressEvent('processEvent000_1'),
        },
    },

    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Erik'] = { onTrigger = erikBriefingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Erik'] = quest:progressEvent('processEvent005_1'),
        },

        [bahamut.zone.EASTERN_THANALAN] =
        {
            ['Mnk0j1_Battle_Entry'] = { onPush = dutyEntryOnPush },
        },
    },
}

return quest
