-----------------------------------
-- Quest: Eye of the Dragon
-- Quest ID: 111321
-- Quest Actor: Drg0j1
-- Seq 0: Haurtefert sends the lancer to Alberic in the Coerthas Central Highlands; journal phase 0
-- Seq 10: the fight against an ironshell and three crabfishers; journal phase 1
-- Seq 20: back to Alberic for the Soul of the Dragoon; journal phase 2
-- Seq 30: completed; journal phase 3
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.dragoon.EYE_OF_THE_DRAGON,
    'Quest/SimpleQuestBattle/QuestDirectorDrg0j101')

-- Experience, the Hymn and completion are one native transaction.
quest.settlement = 'native'

quest.rewards =
{
    -- CALIBRATION: the experience and the Hymn are video, wiki and client reward values.
    ['completion:event'] =
    {
        exp = 2661,
        items = { { itemId = bahamut.item.THE_KEEPERS_HYMN, quantity = 1 } },
    },
    -- Native settlement cannot pay a command, so the turn-in learns this one first.
    -- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
    ['command:learned'] = { commands = { bahamut.action.JUMP } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and quest:meetsLevelRequirement(player)
end

-- The duty sends the objectives line itself, so the engine's copy stays out.
quest.canCompleteQuest = function()
    return false
end

local contentName = 'SimpleContentDrg0j101'

quest.contentAreas =
{
    crabs =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Drg0j101',
        content = contentName,
        contentZoneId = bahamut.zone.EAST_SHROUD,
        from = 'currentArea',
        -- The journal text admits four in total.
        maxPartySize = 4,
    },
}

-- The entry and win return, at quest marker 11226002. CALIBRATION: the height and facing.
local dutyPost = { x = 1483.93, y = 15.500, z = -895.23, rot = -1.83 }

local journalByProg = { [0] = 0, [10] = 1, [20] = 2, [30] = 3 }
quest.journalByProg = journalByProg

local markers = bahamut.journalMarker.eyeOfTheDragon

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ALBERIC, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.HAURTEFERT,
        },

        markers = { markers.ALBERIC },
    },

    [1] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Drg0j1_Battle_Entry' },
            bahamut.enpcClass.ALBERIC,
            bahamut.enpcClass.HAURTEFERT,
        },

        markers = { markers.DUTY_ENTRY },
    },

    [2] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ALBERIC, icon = bahamut.questIcon.PLATE },
            bahamut.enpcClass.HAURTEFERT,
        },

        markers = { markers.ALBERIC_REPORT },
    },

    [3] = {},
}

local function inDuty(player)
    local area = player:getPrivateArea()
    return area ~= nil and area.name == contentName
end

-- Owner ruling: only the player who started the fight is credited.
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

    local function stillWinning()
        return bahamut.quest.isSameRun(quest, player, activeQuest, 10) and inDuty(player)
    end

    waitForSignal(bahamut.instance.outcomes[contentName].winSignal)
    if not stillWinning() then
        return
    end

    -- The noticeEvent stays open until the teardown.
    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if stillWinning() then
        quest:delegate(player, activeQuest, 'processEventNQ')
    end

    if not stillWinning() then
        player:endEvent()
        return
    end

    -- Captured order on the Warrior win: the toast, its log line, then the journal line.
    player:sendUserData('attention', getWorldMaster(), '', bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE,
        quest.questId)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE,
        bahamut.messageType.SYSTEM, quest.questId)
    if quest:advanceTo(player, 20, 'crabs:defeated') ~= 'applied' then
        player:endEvent()
        return
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, dutyPost.x, dutyPost.y, dutyPost.z, dutyPost.rot,
        bahamut.zone.EAST_SHROUD)
end

-- Event names: xivl-client-scripts:lua/registry.json (Drg0j1). The argument picks
-- the greeting, and video shows the one for 1.
local haurtefertOfferOnTrigger = quest:offerStep('processEventStart', 'Drg0j1', 1)

local albericBriefingOnTrigger = quest:sceneStep('processEventAlberic', 10, 'alberic:briefed')

-- CALIBRATION: the retail refusal text is unknown.
local entrantRefusals =
{
    partyTooLarge = 'Your party is too large to enter this duty together.',
    memberNotReady = 'A party member is not ready to enter this duty.',
}

-- A failed fight keeps Prog 10, so the same push opens the next attempt.
local function dutyEntryOnPush(player, npc, activeQuest)
    -- The party is checked before the prompt so a refusal costs no answer.
    local entrants, refusal = quest:getContentEntrants(player, 'crabs')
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
        quest:enterContent(player, 'crabs', dutyPost, entrants)
    end
end

-- Native settlement takes neither key items nor commands, so both are granted
-- before it. Each grant skips a held reward, so an interrupted turn-in repeats safely.
local function albericReportOnTrigger(player, npc, activeQuest)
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
                keyItems = { bahamut.item.SOUL_OF_THE_DRAGOON },
            }) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    -- INFERRED: the scene order and arguments follow the captured Warrior turn-in.
    quest:delegate(player, activeQuest, 'processEventClear')
    quest:delegate(player, activeQuest, 'processEventKokuti', bahamut.item.SOUL_OF_THE_DRAGOON)
    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 7, 9, 10)
    player:endEvent()

    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or
        not quest:meetsLevelRequirement(player) or
        not bahamut.questItems.giveRewardKeyItem(player, bahamut.item.SOUL_OF_THE_DRAGOON) then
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
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Haurtefert'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = haurtefertOfferOnTrigger,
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
            ['Haurtefert'] = quest:progressEvent('processEventStartAfter'),
        },

        [bahamut.zone.COERTHAS_CENTRAL_HIGHLANDS] =
        {
            ['Alberic'] = { onTrigger = albericBriefingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Haurtefert'] = quest:progressEvent('processEventStartAfter'),
        },

        [bahamut.zone.COERTHAS_CENTRAL_HIGHLANDS] =
        {
            ['Alberic'] = quest:progressEvent('processEventAlbericAfter'),
        },

        [bahamut.zone.EAST_SHROUD] =
        {
            ['Drg0j1_Battle_Entry'] = { onPush = dutyEntryOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Haurtefert'] = quest:progressEvent('processEventStartAfter'),
        },

        [bahamut.zone.COERTHAS_CENTRAL_HIGHLANDS] =
        {
            ['Alberic'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = albericReportOnTrigger,
            },
        },
    },
}

return quest
