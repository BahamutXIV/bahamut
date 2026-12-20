-----------------------------------
-- Quest: The Price of Integrity
-- Quest ID: 111401
-- Quest Actor: Com0l1
-- Wiki: https://bahamut.miraheze.org/wiki/The_Price_of_Integrity
-- Seq 0: Guincum sends the recruit to Walcher at Wineport; journal phase 0
-- Seq 10: the trigger east of Wineport opens Urianger's trial against the
--         peiste familiar; journal phase 1
-- Seq 20: back to Walcher for the agreement; journal phase 2
-- Seq 30: the Signed Agreement to Guincum in Maelstrom Command; journal phase 3
-- Seq 40: completed; journal phase 4
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.maelstrom.THE_PRICE_OF_INTEGRITY, 'Quest/SimpleQuestBattle/QuestDirectorCom0l101')

-- Completion takes the Signed Agreement, pays and completes in one native transaction.
quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (row for client_quest_id 111401).
    ['completion:event'] =
    {
        exp = 1760,
        consume = { { itemId = bahamut.item.SIGNED_AGREEMENT, quantity = 1, package = bahamut.inventoryLocation.KEYITEMS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        -- Calibration, not retail: a member of another company is not offered the Maelstrom's first quest.
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.MAELSTROM)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 40
end

quest.contentAreas =
{
    familiar =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Com0l101',
        content = 'SimpleContentCom0l101',
        contentZoneId = bahamut.zone.EASTERN_LA_NOSCEA,
        from = 'currentArea',
        -- The journal says 'Up to two party members may accompany you.' (SHQbmJv_c54 4:45); three entrants share one copy (x0Ws90msjRU 3:51).
        maxPartySize = 3,
    },
}

-- Retail asks 'Duty calls' on arrival with no NPC there (UZ0mR7F958I 10:10, x0Ws90msjRU 3:40);
-- Urianger appears only in COM0L105. xivl-client-data:docs/quest-marker-rows.md (Rows 11150001-11150003).
local uriangerPost = { x = 1528.580, y = 60.753, z = -1258.280, rot = 2.474 }

local journalByProg = { [0] = 0, [10] = 1, [20] = 2, [30] = 3, [40] = 4 }
quest.journalByProg = journalByProg

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.WALCHER, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM,
        },

        markers = { bahamut.journalMarker.thePriceOfIntegrity.WALCHER },
    },

    [1] =
    {
        enpcs =
        {
            -- The push circle is the class's shared radius 6 (calibration, not retail).
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0l1_Urianger_Trigger' },
            bahamut.enpcClass.WALCHER,
            bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM,
        },

        markers = { bahamut.journalMarker.thePriceOfIntegrity.URIANGER },
    },

    [2] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.WALCHER, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM,
        },

        markers = { bahamut.journalMarker.thePriceOfIntegrity.WALCHER },
    },

    [3] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM, icon = bahamut.questIcon.PLATE },
            bahamut.enpcClass.WALCHER,
        },

        -- Marker 11150003 is filed once, under its Com0l2 name.
        markers = { bahamut.journalMarker.testingTheWaters.GUINCUM },
    },

    [4] = {},
}

-- Limsa starters are recognized (x0Ws90msjRU description); the server producer is unidentified.
local function recognized(player)
    return player:getInitialTown() == bahamut.initialTown.LIMSA_LOMINSA and 1 or 0
end

-- Parameter 3 picks phase 2's row 265 over 232; parameter 2 stays 0 (no Signed Agreement under Reward
-- at w3G1mj27QzA 13:29). xivl-client-data:docs/grand-company-dialogue-variants.md (Journal parameter branches).
quest.getJournalInformation = function(player, activeQuest)
    return 0, recognized(player)
end

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.grandCompany.maelstrom.THE_PRICE_OF_INTEGRITY)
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

    waitForSignal(bahamut.instance.outcomes.SimpleContentCom0l101.winSignal)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    -- COM0l110 picks row 34 for register value 1, else 58; the argument-to-register feed is unproven.
    -- xivl-decomp:docs/event/grand-company-mission-bytecode.md (Aftermath recognition branch).
    quest:delegate(player, activeQuest, 'processEvent_030', recognized(player))
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    -- Objectives complete directly precedes the journal line; unbind leads in most 1.19 runs
    -- (rOzK4sWzgkM 3:01, UZ0mR7F958I 13:58) and trails in others (SHQbmJv_c54 9:25).
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    attentionMessage(player, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
    -- The applied transition prints the journal line.
    if quest:advanceTo(player, 20, 'familiar:defeated') ~= 'applied' then
        return
    end

    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, uriangerPost.x, uriangerPost.y, uriangerPost.z, uriangerPost.rot, bahamut.zone.EASTERN_LA_NOSCEA)
end

-- Event names: xivl-client-scripts:lua/registry.json (Com0l1 entries).
local guincumOfferOnTrigger = quest:offerStep('processEventGUINCUMStart', 'Com0l1')

-- Each talk below acts only for the run and progress that opened its scene.
local walcherBriefingOnTrigger = quest:sceneStep('processEvent_010', 10, 'walcher:briefed')

-- A failed trial keeps Prog 10, so the same push opens the next attempt.
local function uriangerTriggerOnPush(player, npc, activeQuest)
    -- The party is checked before the prompt so a refusal costs no answer.
    local entrants, refusal = quest:getContentEntrants(player, 'familiar')
    if entrants == nil then
        if refusal == 'partyTooLarge' then
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.CONTENT_MEMBER_LIMIT, bahamut.messageType.SYSTEM,
                quest.contentAreas.familiar.maxPartySize)
        else
            -- Calibration, not retail: the retail refusal text is unidentified.
            player:sendMessage(bahamut.messageType.SYSTEM, '', 'A party member is not ready to enter this duty.')
        end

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

-- The step waits on the agreement, so a full key item package retries on the next talk.
local function walcherAgreementOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEvent_040')
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    if bahamut.questItems.giveKeyItem(player, bahamut.item.SIGNED_AGREEMENT) then
        quest:advanceTo(player, 30, 'agreement:granted')
    end
end

local function walcherReminderOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEvent_040_1')
    player:endEvent()
    if bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        bahamut.questItems.giveKeyItem(player, bahamut.item.SIGNED_AGREEMENT)
    end
end

local function guincumClearOnTrigger(player, npc, activeQuest)
    if not bahamut.questItems.has(player, bahamut.item.SIGNED_AGREEMENT) then
        quest:delegate(player, activeQuest, 'processEvent_000')
        player:endEvent()
        return
    end

    -- The run and its progress are taken before the wait, so an abandon and
    -- re-add while the scene is open cannot settle the new run.
    local owned = player:getQuest(bahamut.quest.grandCompany.maelstrom.THE_PRICE_OF_INTEGRITY)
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
        [bahamut.zone.MAELSTROM_COMMAND] =
        {
            ['Storm_Guincum'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = guincumOfferOnTrigger,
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

        [bahamut.zone.MAELSTROM_COMMAND] =
        {
            ['Storm_Guincum'] = quest:progressEvent('processEvent_000'),
        },

        [bahamut.zone.EASTERN_LA_NOSCEA] =
        {
            ['Q_Walcher'] = { onTrigger = walcherBriefingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.MAELSTROM_COMMAND] =
        {
            ['Storm_Guincum'] = quest:progressEvent('processEvent_000'),
        },

        [bahamut.zone.EASTERN_LA_NOSCEA] =
        {
            ['Q_Walcher'] = quest:progressEvent('processEvent_010_1'),
            ['Com0l1_Urianger_Trigger'] = { onPush = uriangerTriggerOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.MAELSTROM_COMMAND] =
        {
            ['Storm_Guincum'] = quest:progressEvent('processEvent_000'),
        },

        [bahamut.zone.EASTERN_LA_NOSCEA] =
        {
            ['Q_Walcher'] = { onTrigger = walcherAgreementOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.MAELSTROM_COMMAND] =
        {
            ['Storm_Guincum'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = guincumClearOnTrigger,
            },
        },

        [bahamut.zone.EASTERN_LA_NOSCEA] =
        {
            ['Q_Walcher'] = { onTrigger = walcherReminderOnTrigger },
        },
    },
}

return quest
