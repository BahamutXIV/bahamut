-----------------------------------
-- Quest: Paladin's Pledge
-- Quest ID: 111281
-- Quest Actor: Pld0j1
-- Seq 0: Lulutsu sends the gladiator to Jenlyns in Ul'dah; journal phase 0
-- Seq 10: the fight against four wandering enemies; journal phase 1
-- Seq 20: back to Jenlyns for the Soul of the Paladin; journal phase 2
-- Seq 30: completed; journal phase 3
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.paladin.PALADINS_PLEDGE,
    'Quest/SimpleQuestBattle/QuestDirectorPld0j101')

-- Experience, the Hymn, the crystal and completion are one native transaction.
quest.settlement = 'native'

quest.rewards =
{
    -- CALIBRATION: the experience and the Hymn are wiki and video values.
    ['completion:event'] =
    {
        exp = 2661,
        items = { { itemId = bahamut.item.THE_KEEPERS_HYMN, quantity = 1 } },
        consume = { { itemId = bahamut.item.ENGRAVED_CRYSTAL, quantity = 1, package = bahamut.inventoryLocation.KEYITEMS } },
    },
    -- Native settlement cannot pay a command, so the turn-in learns this one first.
    -- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
    ['command:learned'] = { commands = { bahamut.action.COVER } },
}

-- Both class levels, whichever class is active.
local function hasClassLevels(player)
    local req = bahamut.quest._levelReqById[quest.questId]
    return player:getClassLevel(req.eligibility.classId) >= req.level and
        player:getClassLevel(req.eligibility.secondaryClassId) >= req.eligibility.secondaryLevel
end

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and quest:meetsLevelRequirement(player)
end

-- The duty sends the retail objectives line itself, so the engine's copy stays out.
quest.canCompleteQuest = function()
    return false
end

quest.onAbandonQuest = function(player)
    bahamut.questItems.removeKeyItems(player, { bahamut.item.ENGRAVED_CRYSTAL })
end

local contentName = 'SimpleContentPld0j101'

quest.contentAreas =
{
    wanderers =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Pld0j101',
        content = contentName,
        contentZoneId = bahamut.zone.WESTERN_THANALAN,
        from = 'currentArea',
        -- The journal text admits four in total.
        maxPartySize = 4,
    },
}

-- CALIBRATION: the entry and win return, at battle marker 11224002.
local dutyPost = { x = -1800.8, y = 72.259, z = 0.82, rot = 0 }

-- CALIBRATION: video shows 7 to 9 s from the last defeat to the objectives line.
local objectiveDelaySeconds = 8
-- CALIBRATION: the wait between the objectives line and the scene.
local sceneDelaySeconds = 4
-- One from each of the four enemies.
local ashesCount = 4

local journalByProg = { [0] = 0, [10] = 1, [20] = 2, [30] = 3 }
quest.journalByProg = journalByProg

local markers = bahamut.journalMarker.paladinsPledge

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.JENLYNS, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.LULUTSU,
        },

        markers = { markers.JENLYNS },
    },

    [1] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Pld0j1_Battle_Entry' },
            bahamut.enpcClass.JENLYNS,
            bahamut.enpcClass.LULUTSU,
        },

        markers = { markers.DUTY_ENTRY },
    },

    [2] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.JENLYNS, icon = bahamut.questIcon.PLATE },
            bahamut.enpcClass.LULUTSU,
        },

        markers = { markers.JENLYNS_REPORT },
    },

    [3] = {},
}

local function inDuty(player)
    local area = player:getPrivateArea()
    return area ~= nil and area.name == contentName
end

-- Captured order: the toast, then its log line. Sent from the event, so only the starter gets them.
local function toastLine(player, messageId, ...)
    player:sendUserData('attention', getWorldMaster(), '', messageId, ...)
    player:sendGameMessage(getWorldMaster(), messageId, bahamut.messageType.SYSTEM, ...)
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

    -- Retail shows the ashes and the quest keeps none.
    toastLine(player, bahamut.gameMessage.OBTAIN_ITEM, bahamut.item.ASHES_OF_THE_FALLEN, ashesCount)
    wait(objectiveDelaySeconds)
    if not stillWinning() then
        return
    end

    toastLine(player, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)

    wait(sceneDelaySeconds)
    if not stillWinning() then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if stillWinning() then
        quest:delegate(player, activeQuest, 'processEvent010')
    end

    if not stillWinning() then
        player:endEvent()
        return
    end

    -- The scene shows the crystal, so no item line follows. A full key item package
    -- does not lose the win, as the turn-in adds a missing crystal.
    bahamut.questItems.holdKeyItem(player, bahamut.item.ENGRAVED_CRYSTAL)
    if quest:advanceTo(player, 20, 'wanderers:defeated') ~= 'applied' then
        player:endEvent()
        return
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, dutyPost.x, dutyPost.y, dutyPost.z, dutyPost.rot,
        bahamut.zone.WESTERN_THANALAN)
end

-- Event names: xivl-client-scripts:lua/registry.json (Pld0j1).
local offerStep = quest:offerStep('processEventLULUTSUStart', 'Pld0j1')

local function lulutsuOfferOnTrigger(player)
    if not quest:meetsLevelRequirement(player) then
        -- CALIBRATION: the trigger for this refusal scene is inferred from its text.
        quest:delegate(player, getStaticActor('Pld0j1'), 'processEventChuui')
        player:endEvent()
        return
    end

    return offerStep()
end

local jenlynsBriefingOnTrigger = quest:sceneStep('processEvent082', 10, 'jenlyns:briefed')

-- CALIBRATION: the retail refusal text is unknown.
local entrantRefusals =
{
    partyTooLarge = 'Your party is too large to enter this duty together.',
    memberNotReady = 'A party member is not ready to enter this duty.',
}

-- A failed fight keeps Prog 10, so the same push opens the next attempt.
local function dutyEntryOnPush(player, npc, activeQuest)
    -- The party is checked before the prompt so a refusal costs no answer.
    local entrants, refusal = quest:getContentEntrants(player, 'wanderers')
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
        quest:enterContent(player, 'wanderers', dutyPost, entrants)
    end
end

-- Native settlement takes neither a new key item nor commands, so both are granted
-- before it. Each grant skips a held reward, so an interrupted turn-in repeats safely.
local function jenlynsReportOnTrigger(player, npc, activeQuest)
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

    -- Room for the whole reward is checked before any scene, and a lost crystal
    -- comes back for the settlement to take.
    if bahamut.questReward.check(player,
            {
                items = quest.rewards['completion:event'].items,
                keyItems = { bahamut.item.SOUL_OF_THE_PALADIN, bahamut.item.ENGRAVED_CRYSTAL },
            }) ~= bahamut.invError.SUCCESS or
        not bahamut.questItems.holdKeyItem(player, bahamut.item.ENGRAVED_CRYSTAL) then
        player:endEvent()
        return
    end

    quest:delegate(player, activeQuest, 'processEvent020')
    quest:delegate(player, activeQuest, 'processEventKokuti', bahamut.item.SOUL_OF_THE_PALADIN)
    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 7, 9, 10)
    player:endEvent()

    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or
        not quest:meetsLevelRequirement(player) or
        not bahamut.questItems.giveRewardKeyItem(player, bahamut.item.SOUL_OF_THE_PALADIN) then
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

-- An off-class gladiator with both levels is offered the quest and refused.
local function offerCheck(player)
    return quest:isUntaken(player) and hasClassLevels(player)
end

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,
        check = offerCheck,

        [bahamut.zone.ULDAH] =
        {
            ['Lulutsu'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = lulutsuOfferOnTrigger,
            },
        },
    },
}

quest.sections =
{
    -- Lulutsu's reminder sits below her gladiator routes, so the two never tie.
    {
        priority = bahamut.questPriority.FALLBACK,

        check = function(player, prog)
            return prog < 30
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Lulutsu'] = quest:progressEvent('processEvent055'),
        },
    },

    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Jenlyns'] = { onTrigger = jenlynsBriefingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Jenlyns'] = quest:progressEvent('processEvent083'),
        },

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Pld0j1_Battle_Entry'] = { onPush = dutyEntryOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Jenlyns'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = jenlynsReportOnTrigger,
            },
        },
    },
}

return quest
