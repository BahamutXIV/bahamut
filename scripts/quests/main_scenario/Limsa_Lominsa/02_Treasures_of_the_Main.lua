-----------------------------------
-- Quest: Treasures of the Main
-- Quest ID: 110002
-- Quest Actor: Man0l1
-- Wiki: https://bahamut.miraheze.org/wiki/Treasures_of_the_Main
-- Seq 0:  guild arrival, then talk Baderon
-- Seq 3:  attune at the Bearded Rock
-- Seq 5:  report attunement to Baderon
-- Seq 6:  receive Baderon's recommendation
-- Seq 7:  the Culinarians' and Marauders' guild errands
-- Seq 35: the Fishermen's guild
-- Seq 40: the hand signals
-- Seq 48: Zephyr Gate
-- Seq 50: the escort duty
-- Seq 55: the lighthouse corpse
-- Seq 60: talk to Sisipu
-- Seq 65: the guild return
-- Seq 70: linkpearl call, then advance to the forge
-- Seq 75: the forge
-- Seq 80: H'naanza
-- Seq 85: the forge exit
-- Seq 90: the closing call before the reward
-- Seq 92: return to Baderon for the reward
-- Seq 93: the completion journal write
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN, 'Quest/QuestDirectorMan0l101')

quest.flags =
{
    LeftMaraudersGuild = 0,
}

-- Journal counter slots.
quest.counters =
{
    culinarian = 0, -- Culinarians' guild errand sub-step
    marauder = 1,   -- Marauders' guild errand sub-step
    emoteTest = 2,  -- hand-signal emote-test step
}

quest.rewards =
{
    ['fisher:guild'] = { gil = 3000 },
    -- 6000 gil + 200 exp per client quest_new_reward.csv row 110002.
    ['completion:event'] = { exp = 200, gil = 6000 },
}

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 92
end

quest.contentAreas =
{
    escort =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man0l101',
        content = 'SimpleContentMan0l101',
        contentZoneId = bahamut.zone.LOWER_LA_NOSCEA,
        from = 'currentArea',
    },
}

-- Baderon and Bodenolf each answer through two concrete actors sharing this
-- zone id (the public-area and Man0l1 private-area copies), so one hook
-- table serves both names under a single group key.
quest.npcAliases =
{
    Baderon = { 'Baderon', 'Man0l1_Baderon' },
    Bodenolf = { 'Bodenolf', 'Man0l1_Bodenolf' },
}

local textId = bahamut.questText.treasuresOfTheMain

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            bahamut.enpcClass.YSHTOLA,
            bahamut.enpcClass.CRAPULOUS_ADVENTURER,
            bahamut.enpcClass.DUPLICITOUS_TRADER,
            bahamut.enpcClass.DEBONAIR_PIRATE,
            bahamut.enpcClass.ONYXHAIRED_ADVENTURER,
            bahamut.enpcClass.SKITTISH_ADVENTURER,
            bahamut.enpcClass.RELAXING_ADVENTURER,
            bahamut.enpcClass.MYTESYN,
            bahamut.enpcClass.COCKAHOOP_COCKSWAIN,
            bahamut.enpcClass.SENTENIOUS_SELLSWORD,
            bahamut.enpcClass.SOLICITOUS_SELLSWORD,
            -- Class-wide: the registry has only generic aliases, and both
            -- placements in this zone are the arrival boundaries.
            { enpc = bahamut.enpcClass.ULDAH_EXIT_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.BADERON,            icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.BADERON },
    },

    [3] =
    {
        enpcs =
        {
            bahamut.enpcClass.BADERON,
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.BEARDED_ROCK },
    },

    [5] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.BADERON, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.BADERON },
    },

    [6] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.BADERON, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.BADERON },
    },

    -- The Marauders' errand walks sub-steps that add and drop actors, so this
    -- phase derives its list rather than declaring one.
    [7] =
    {
        enpcs = function(player, prog, activeQuest)
            local culinarianStep = activeQuest:getCounter(quest.counters.culinarian)
            local marauderStep = activeQuest:getCounter(quest.counters.marauder)

            activeQuest:setENpc(bahamut.enpcClass.BADERON, bahamut.questIcon.NONE, true, false, false)
            activeQuest:setENpc(bahamut.enpcClass.CHARLYS, culinarianStep == 0 and bahamut.questIcon.MAP or bahamut.questIcon.NONE, true, false, false)
            activeQuest:setENpc(bahamut.enpcClass.ISAUDOREL, (marauderStep == 0 or marauderStep == 2) and bahamut.questIcon.MAP or bahamut.questIcon.NONE, true, false, false)
            -- Declared at every sub-step so the overlay rides each restream. The
            -- class circle ships disarmed, so only the push flag arms it.
            activeQuest:setENpc(bahamut.enpcClass.MSK_TRIGGER, marauderStep == 1 and bahamut.questIcon.HIDE or bahamut.questIcon.NONE, false, false, marauderStep == 1)
            if marauderStep == 2 then
                activeQuest:setENpc(bahamut.enpcClass.MERLZIRN, bahamut.questIcon.NONE, true, false, false)
            end

            activeQuest:setENpc(bahamut.enpcClass.NERVOUS_BARRACUDA, bahamut.questIcon.NONE, true, false, false)
            activeQuest:setENpc(bahamut.enpcClass.INTIMIDATING_BARRACUDA, bahamut.questIcon.NONE, true, false, false)
            activeQuest:setENpc(bahamut.enpcClass.OVEREAGER_BARRACUDA, bahamut.questIcon.NONE, true, false, false)
            activeQuest:setENpc(bahamut.enpcClass.SOPHISTICATED_BARRACUDA, bahamut.questIcon.NONE, true, false, false)
            activeQuest:setENpc(bahamut.enpcClass.SMIRKING_BARRACUDA, bahamut.questIcon.NONE, true, false, false)
            activeQuest:setENpc(bahamut.enpcClass.MANNSKOEN, bahamut.questIcon.NONE, true, false, false)
            activeQuest:setENpc(bahamut.enpcClass.TOTORUTO, bahamut.questIcon.NONE, true, false, false)
            activeQuest:setENpc(bahamut.enpcClass.ADVENTURER1, bahamut.questIcon.NONE, true, false, false)
            activeQuest:setENpc(bahamut.enpcClass.ADVENTURER2, bahamut.questIcon.NONE, true, false, false)
            activeQuest:setENpc(bahamut.enpcClass.ADVENTURER3, bahamut.questIcon.NONE, true, false, false)
            -- Leg-04's public push_msk copy at the guild exit shares this
            -- class, so the icon arms only alongside the step-3 push.
            activeQuest:setENpc(bahamut.enpcClass.ECHO_EXIT_TRIGGER, marauderStep == 3 and bahamut.questIcon.HIDE or bahamut.questIcon.NONE, false, false, marauderStep == 3)
            if marauderStep >= 4 and not quest:getFlag(activeQuest, 'LeftMaraudersGuild') then
                quest:setFlag(activeQuest, 'LeftMaraudersGuild', true)
                getWorldManager():warpToPublicArea(player)
            end
        end,

        markers =
        {
            { marker = bahamut.journalMarker.treasuresOfTheMain.CUL_GUILD, when = function(player, prog, activeQuest) return activeQuest:getCounter(quest.counters.culinarian) == 0 end },
            { marker = bahamut.journalMarker.treasuresOfTheMain.MSK_GUILD, when = function(player, prog, activeQuest) return activeQuest:getCounter(quest.counters.marauder) < 4 end },
        },
    },

    [35] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.NNMULIKA, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.FSH_GUILD },
    },

    [40] =
    {
        enpcs =
        {
            bahamut.enpcClass.NNMULIKA,
            { enpc = bahamut.enpcClass.SISIPU_EMOTE, icon = bahamut.questIcon.MAP, emote = true },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.FSH_GUILD },
    },

    [48] =
    {
        enpcs =
        {
            bahamut.enpcClass.BADERON,
            bahamut.enpcClass.NNMULIKA,
            { enpc = bahamut.enpcClass.ZEPHYR_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.ZEPHYR_GATE },
    },

    -- Phase 50 is the mid-duty phase; an abandoned run re-arms the gate so
    -- the push route can restart a fresh instance.
    [50] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ZEPHYR_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },
    },

    [55] =
    {
        enpcs =
        {
            bahamut.enpcClass.GLASSYEYED_CORPSE,
            bahamut.enpcClass.FEARSTRICKEN_CORPSE,
            bahamut.enpcClass.SISIPU,
            { enpc = bahamut.enpcClass.WINDWORN_CORPSE, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.LIGHTHOUSE },
    },

    [60] =
    {
        enpcs =
        {
            bahamut.enpcClass.WINDWORN_CORPSE,
            bahamut.enpcClass.GLASSYEYED_CORPSE,
            bahamut.enpcClass.FEARSTRICKEN_CORPSE,
            { enpc = bahamut.enpcClass.SISIPU, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.SISIPU },
    },

    [65] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.FSH_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.FSH_GUILD },
    },

    [75] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.BODENOLF, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.ARM_BSM_GUILD },
    },

    [80] =
    {
        enpcs =
        {
            bahamut.enpcClass.TATTOOED_PIRATE,
            bahamut.enpcClass.IOFA,
            bahamut.enpcClass.BODENOLF,
            bahamut.enpcClass.MIMIDOA,
            bahamut.enpcClass.JOELLAUT,
            bahamut.enpcClass.WERNER,
            bahamut.enpcClass.HIHINE,
            bahamut.enpcClass.TRINNE,
            { enpc = bahamut.enpcClass.HNAANZA, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.HNAANZA },
    },

    [85] =
    {
        enpcs =
        {
            bahamut.enpcClass.HNAANZA,
            bahamut.enpcClass.TATTOOED_PIRATE,
            bahamut.enpcClass.WERNER,
            bahamut.enpcClass.HIHINE,
            bahamut.enpcClass.TRINNE,
            { enpc = bahamut.enpcClass.ECHO_EXIT_TRIGGER2, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.GUILD_EXIT },
    },

    [92] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.BADERON, icon = bahamut.questIcon.PLATE },
        },

        markers = { bahamut.journalMarker.treasuresOfTheMain.BADERON },
    },
}

local npcLsMsgs =
{
    { textId.AETHERYTE_CAMP_DIRECTIONS },                                                                              -- SEQ_003: the attunement tutorial line
    { textId.GUILD_INITIATION_ASK,     textId.EIGHTH_UNIT_STORY,  textId.FISHER_GUILD_PITCH },                         -- SEQ_007: both guild errands done
    { textId.LIGHTHOUSE_REPORT_OPEN,   textId.FORGE_ROUSING_CALL, textId.FORGE_DIRECTIONS },                           -- SEQ_070: the lighthouse report
    { textId.FORGE_IMPRESSION,         textId.SMITTY_ECONOMY,     textId.REAVERS_CUDAS_FEUD, textId.RETURN_TO_WENCH }, -- SEQ_090: the closing call before the reward
}

-- The linkshell sender is a display id rather than an ENpc actor class.

local function areBothErrandsDone(activeQuest)
    return activeQuest:getCounter(quest.counters.culinarian) >= 1 and
        activeQuest:getCounter(quest.counters.marauder) >= 4
end

local function announceErrandsDone(player, activeQuest)
    player:sendGameMessage(activeQuest, textId.LINKPEARL_TUTORIAL, bahamut.messageType.SYSTEM)
    player:sendGameMessage(activeQuest, textId.LINKPEARL_MENU_HINT, bahamut.messageType.SYSTEM)
    activeQuest:newNpcLsMsg(1)
end

quest.onStart = function(player, activeQuest)
    quest:transition(player,
        {
            milestone = 'quest:start',
            prog = { from = quest:getProg(player), to = 0 },
            journal = { phase = 0 },
            cause = 'immediate',
        })

    quest:delegate(player, activeQuest, 'processEvent010')
    player:sendGameMessage(activeQuest, textId.INSTANCE_INTRO, bahamut.messageType.SYSTEM)
    player:sendGameMessage(activeQuest, textId.INSTANCE_EXIT_RULE, bahamut.messageType.SYSTEM)
    player:endEvent()
    getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 2, 15, -459.620, 40.001, 196.370, 2.011, bahamut.zone.LIMSA_LOMINSA)
end

-- The errands pack only opens once both errands are in; before that the
-- attunement pack still answers phase 7.
quest.npcLsFlow =
{
    sender = bahamut.displayName.BADERON,
    packs =
    {
        [3] = npcLsMsgs[1],
        [7] = function(player, activeQuest)
            return areBothErrandsDone(activeQuest) and npcLsMsgs[2] or npcLsMsgs[1]
        end,
        [35] = npcLsMsgs[2],
        [70] = npcLsMsgs[3],
        [75] = npcLsMsgs[3],
        [90] = npcLsMsgs[4],
        [92] = npcLsMsgs[4],
    },
    advances =
    {
        [7] =
        {
            to = 35,
            milestone = 'errands:complete',
            when = function(player, activeQuest) return areBothErrandsDone(activeQuest) end,
        },
        [70] = { to = 75, milestone = 'linkshell:075' },
        [90] = { to = 92, milestone = 'linkshell:092' },
    },
    onFirstRead = function(player, activeQuest, phase)
        if phase ~= 3 then
            return
        end

        bahamut.widgets.showTutorialSuccess(player, bahamut.uiText.NPC_LINKPEARL_SUCCESS)
        bahamut.widgets.closeTutorial(player)
        bahamut.widgets.endTutorial(player)
    end,
}

quest.onNotice = function(player, activeQuest, target)
    if quest:getProg(player) == 3 then
        dismissNowLoadingVeil(player, activeQuest)
        callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventTu_001')
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- The attunement tutorial's post-warp notice needs its own director (the
-- zone change lands before the client can rejoin this quest's own),
-- forwarding straight back to quest.onNotice above.
quest.afterWarpDirector = 'AfterQuestWarpDirector'

-- The pending camp step also accepts a retouch after normal attunement.
quest.onAetheryteAttune = function(player, activeQuest, aetheryte)
    if quest:getProg(player) ~= 3 or
        player:getZoneId() ~= bahamut.zone.LOWER_LA_NOSCEA or
        aetheryte:getActorClassId() ~= bahamut.aetheryte.CAMP_BEARDED_ROCK then
        return nil
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent025')
    return
    {
        milestone = 'camp:attuned',
        prog = { from = 3, to = 5 },
        journal = { phase = 5 },
        cause = 'coroutineComplete',
    }
end

quest.getJournalInformation = function(player, activeQuest)
    return 0, activeQuest:getCounter(quest.counters.culinarian) * 5,
        activeQuest:getCounter(quest.counters.marauder) * 5
end

-- The waiter supplies the completion cause.
local function finishEscort(player)
    quest:transition(player,
        {
            milestone = 'escort:complete',
            prog = { from = quest:getProg(player), to = 55 },
            journal = { phase = 55 },
            cause = 'coroutineComplete',
        })
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 2, 15, 137.440, 60.330, 1322.000, -1.600, bahamut.zone.LOWER_LA_NOSCEA)
end

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN)
    if activeQuest == nil then
        return
    end

    -- Slot 66 dismisses the loading veil armed by noticeEvent.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'questBaseRewardSeting')

    player:endEvent()
    waitForSignal('escortComplete')

    -- Every park can outlive its handle, so each waiter step resolves the quest
    -- again and stops unless the escort duty is still the live phase.
    if quest:getActiveAt(player, 50) == nil then
        return
    end

    wait(2)
    if quest:getActiveAt(player, 50) == nil then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    activeQuest = quest:getActiveAt(player, 50)
    if activeQuest == nil then
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent605', nil, nil, nil)
    if quest:getActiveAt(player, 50) == nil then
        return
    end

    finishEscort(player)
end

-- Section actions below run from the interaction dispatch, which records the
-- provenance their journal writes stand at.
local function completeErrandAtCharlys(player, npc, activeQuest)
    if activeQuest:getCounter(quest.counters.culinarian) ~= 0 then
        return
    end

    activeQuest:incrementCounter(quest.counters.culinarian, 1)
    if activeQuest:getCounter(quest.counters.marauder) >= 4 then
        announceErrandsDone(player, activeQuest)
    end

    -- Counter-gated with no transition to key on, so the errand pays here.
    bahamut.questReward.grant(player, { gil = 2000 })
    npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    activeQuest:updateENpcs()
end

local advanceToHnaanza = quest:advanceHandler(quest:advance('hnaanza:briefing', 80))

local advanceToForgeExit = quest:advanceHandler(quest:advance('guild:briefing', 85))

local advanceToHandSignals = quest:advanceHandler(quest:advance('guild:attune', 40))

local advanceToSisipu = quest:advanceHandler(quest:advance('corpse:found', 60))

local advanceToGuildReturn = quest:advanceHandler(quest:advance('sisipu:return', 65))

local advanceToLinkpearl = quest:advanceHandler(quest:advance('fisher:guild', 70))

local advanceToEscort = quest:advanceHandler(quest:advance('escort:start', 50))

local function startEscortDuty(player, npc, activeQuest)
    local contentArea = quest:createContentArea(player, 'escort')
    if contentArea == nil then
        player:endEvent()
        return
    end

    local director = contentArea:getContentDirector()
    player:addDirector(director)
    director:startDirector(false)
    player:setLoginDirector(director)

    quest:delegate(player, activeQuest, 'processEvent604')

    -- Prog only advances from a completed slice, so escort:start records
    -- after processEvent604's park resumes; advanceToEscort inherits that
    -- coroutineComplete cause. Phase 50 means an abandoned run already
    -- consumed the transition on the way in.
    if activeQuest:getPhase() ~= 50 then
        advanceToEscort(player, npc, activeQuest)
    end

    player:endEvent()

    -- Kick must ride the warp flush. Earlier delivery corrupts the notice record.
    player:kickEvent(director, 'noticeEvent', true)

    getWorldManager():changeZoneContent(player, contentArea, -63.250, 33.150, 164.510, 0.800, 16)
end

local function escortDutyOnFinish(player, npc, activeQuest, eventName, cause, result)
    -- The client's answer to the duty confirm arrives as the completion's
    -- trailing result: a declined confirm must leave the duty unstarted.
    if result ~= 1 then
        player:endEvent()
        return
    end

    startEscortDuty(player, npc, activeQuest)
end

-- The gate trigger spawns in Lower La Noscea (128) but sits on the seam with
-- Limsa (133): the client can fire the push before the seamless crossing
-- flips the player's zone id, so the section answers under both zone keys.
local zephyrGateEscortPush =
{
    ['Seafld0_Push_Limsa_Entrance'] =
    {
        onPush = quest:progressEvent('contentsJoinAskInBasaClass'),
        onTrigger = quest:progressEvent('contentsJoinAskInBasaClass'),
    },

    onFinish =
    {
        ['contentsJoinAskInBasaClass'] = escortDutyOnFinish,
    },
}

local advanceToClosingCall = quest:advanceHandler(quest:advance('guild:exit', 90))

local advanceToRecommendation = quest:advanceHandler(quest:advance('baderon:recommendation', 7))

local advanceToAttuned = quest:advanceHandler(quest:advance('baderon:attuned', 6))

-- The pearl read advances this beat; the talk route is the self-heal for a
-- character whose pearl was consumed before the advance landed, so it fires
-- only once no pearl is pending.
local advanceToFishermen = quest:advanceHandler(quest:advance('errands:complete', 35))

local function errandsDoneOnFinish(player, npc, activeQuest)
    if areBothErrandsDone(activeQuest) and activeQuest:getNpcLsFrom() == 0 then
        advanceToFishermen(player, npc, activeQuest)
    end
end

-- The recommendation is a normal-package item that the client announces as a key
-- item, so room is checked here and the grant stays with its message.
local function recommendationOnFinish(player, npc, activeQuest)
    local recommendation = { items = { { itemId = bahamut.item.BADERONS_RECOMMENDATION } } }
    if bahamut.questReward.check(player, recommendation) ~= bahamut.invError.SUCCESS then
        return
    end

    if advanceToRecommendation(player, npc, activeQuest) == 'applied' then
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_KEY_ITEM, bahamut.messageType.SYSTEM, bahamut.item.BADERONS_RECOMMENDATION)
        player:getItemPackage(bahamut.inventoryLocation.NORMAL):addItem(bahamut.item.BADERONS_RECOMMENDATION, 1, 1)
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local completeForBaderon = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 93 },
        journal = { phase = 93 },
    })

local function baderonTurnInOnFinish(player, npc, activeQuest)
    -- Prog only advances from a completed slice: fire the reward dialog's
    -- park before the transition records completion:event.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    if completeForBaderon(player, npc, activeQuest) == 'applied' then
        player:completeQuest(bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN)
    end
end

local errandOpening = quest:progressEvent('processEvent030')
local errandSmallTalk = quest:progressEvent('processEvent030_2')
local marauderBriefing = quest:progressEvent('processEvent035')
local marauderReminder = quest:progressEvent('processEvent035_2')
local marauderEchoEntry = quest:progressEvent('processEvent050')
local attunementReminder = quest:progressEvent('processEvent020_2')
local attunedReport = quest:progressEvent('processEvent026')
local recommendation = quest:progressEvent('processEvent027')
local errandsBothOwed = quest:progressEvent('processEvent027_2')
local culinarianErrandDone = quest:progressEvent('processEvent027_3')
local marauderErrandDone = quest:progressEvent('processEvent027_4')
local zephyrDirections = quest:progressEvent('processEvent602_3')
local lighthouseReport = quest:progressEvent('processEvent615_2')
local forgeBriefing = quest:progressEvent('processEvent632')
local forgeSmallTalk = quest:progressEvent('processEvent632_2')
local handSignalsOpening = quest:progressEvent('processEvent600')

local function charlysOnTrigger(player, npc, activeQuest)
    if activeQuest:getCounter(quest.counters.culinarian) == 0 then
        return errandOpening
    end

    return errandSmallTalk
end

local function isaudorelOnTrigger(player, npc, activeQuest)
    local marauderStep = activeQuest:getCounter(quest.counters.marauder)
    if marauderStep == 0 then
        return marauderBriefing
    elseif marauderStep == 1 then
        return marauderReminder
    elseif marauderStep == 2 then
        return marauderEchoEntry
    end

    return quest:noAction()
end

-- The stair and echo-exit circles are armed for every visitor at spawn and
-- re-arm on each restream, so the handlers own the counter gates.
local mskDescentScene = quest:progressEvent('processEvent040')
local function mskTriggerOnPush(player, npc, activeQuest)
    if activeQuest:getCounter(quest.counters.marauder) ~= 1 then
        return quest:noAction()
    end

    return mskDescentScene
end

local echoExitScene = quest:progressEvent('processEvent060')
local function echoExitOnPush(player, npc, activeQuest)
    if activeQuest:getCounter(quest.counters.marauder) ~= 3 then
        return quest:noAction()
    end

    return echoExitScene
end

-- The opening scene resumes this coroutine before the phase transition.
local function baderonArrivalOnTrigger(player, npc, activeQuest)
    quest:delegate(player, activeQuest, 'processEvent020')
    activeQuest = player:getQuest(bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN)
    if activeQuest == nil then
        return true
    end

    activeQuest:newNpcLsMsg(1)
    quest:transition(player,
        {
            milestone = 'guild:arrival',
            prog = { from = 0, to = 3 },
            journal = { phase = 3 },
            cause = 'coroutineComplete',
        })
    player:endEvent()

    -- The attunement tutorial rides its own director, kicked here so the
    -- client opens it as the zone change lands.
    quest:kickNoticeDirector(player, { startBeforeAdd = true })

    activeQuest:updateENpcs()
    local pos = player:getPos()
    getWorldManager():changeZone(player, nil, 0, 15, pos[0], pos[1], pos[2], pos[3], bahamut.zone.LIMSA_LOMINSA)
    return true
end

local function baderonOnTrigger(player, npc, activeQuest)
    local phase = quest:getProg(player)
    if phase == 3 then
        return attunementReminder
    elseif phase == 5 then
        return attunedReport
    elseif phase == 6 then
        return recommendation
    elseif phase == 7 then
        if activeQuest:getCounter(quest.counters.culinarian) == 1 then
            return culinarianErrandDone
        elseif activeQuest:getCounter(quest.counters.marauder) == 4 then
            return marauderErrandDone
        end

        return errandsBothOwed
    elseif phase == 48 then
        return zephyrDirections
    end

    return lighthouseReport
end

local function hnaanzaOnTrigger(player, npc, activeQuest)
    if quest:getProg(player) == 80 then
        return forgeBriefing
    end

    return forgeSmallTalk
end

local function nnmulikaOnTrigger(player, npc, activeQuest)
    if quest:getProg(player) == 35 then
        return handSignalsOpening
    end

    return quest:noAction()
end

-- The hand-signal test's emote-to-motion map; the live section's onEmote
-- route below is what answers the test.
local emoteMotions =
{
    ['emoteDefault1'] = { motion = 5, textId = 21041 },  -- Bow
    ['emoteDefault2'] = { motion = 7, textId = 21061 },  -- Clap
    ['emoteDefault3'] = { motion = 29, textId = 21281 }, -- Congratulate
    ['emoteDefault4'] = { motion = 28, textId = 21271 }, -- Poke
    ['emoteDefault5'] = { motion = 18, textId = 21171 }, -- Joy
    ['emoteDefault6'] = { motion = 16, textId = 21151 }, -- Wave
}

local handSignalOrder =
{
    'emoteDefault1',
    'emoteDefault2',
    'emoteDefault3',
    'emoteDefault4',
    'emoteDefault5',
    'emoteDefault6',
}

local function sisipuOnTrigger(player, npc, activeQuest)
    local step = activeQuest:getCounter(quest.counters.emoteTest)
    local promptStep = (step == 0) and 1 or step
    quest:delegate(player, activeQuest, 'processEvent601_' .. promptStep)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.TARGET_AND_EMOTE, bahamut.messageType.SYSTEM, 1)
    if step == 0 then
        activeQuest:incrementCounter(quest.counters.emoteTest, 1)
    end

    player:endEvent()
    return true
end

-- A wrong answer replays the step's own prompt; only step 3's retry repeats
-- the hint line.
local function sisipuOnEmote(player, npc, activeQuest, eventName)
    -- An emote outside the six hand signals is not a lesson answer, mirroring
    -- the zone script's own guard.
    local motion = emoteMotions[eventName]
    if motion == nil then
        player:endEvent()
        return true
    end

    player:doEmote(npc.Id, motion.motion, motion.textId)

    wait(2.5)
    -- The emote parks the handler, so the quest is resolved again before the
    -- test step is read or written.
    activeQuest = player:getQuest(bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN)
    if activeQuest == nil then
        return true
    end

    local step = activeQuest:getCounter(quest.counters.emoteTest)
    if step >= 1 and step <= #handSignalOrder then
        if eventName == handSignalOrder[step] then
            if step < #handSignalOrder then
                quest:delegate(player, activeQuest, 'processEvent601_7')
                quest:delegate(player, activeQuest, 'processEvent601_' .. (step + 1))
                player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.TARGET_AND_EMOTE, bahamut.messageType.SYSTEM, 1)
                activeQuest:incrementCounter(quest.counters.emoteTest, 1)
            else
                quest:delegate(player, activeQuest, 'processEvent602')
                player:endEvent()
                getWorldManager():warpToPublicArea(player)
                -- The emote handler supplies the completion cause after resuming.
                quest:transition(player,
                    {
                        milestone = 'hand-signals:complete',
                        prog = { from = 40, to = 48 },
                        journal = { phase = 48 },
                        cause = 'coroutineComplete',
                    })
                return true
            end
        else
            quest:delegate(player, activeQuest, 'processEvent601_8')
            quest:delegate(player, activeQuest, 'processEvent601_' .. step)
            if step == 3 then
                player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.TARGET_AND_EMOTE, bahamut.messageType.SYSTEM, 1)
            end
        end
    end

    player:endEvent()
    activeQuest:updateENpcs()
    return true
end

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 7
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Charlys'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = charlysOnTrigger,
            },

            ['Isaudorel'] =
            {
                -- Retail hides the bubble during the reminder step (msk 1).
                onSpawnGraphic = function(player, activeQuest)
                    local msk = activeQuest:getCounter(quest.counters.marauder)
                    return (msk == 0 or msk == 2) and 0x2 or nil
                end,
                onTrigger = isaudorelOnTrigger,
            },

            ['Msk_Trigger'] =
            {
                onPush = mskTriggerOnPush,
                onTrigger = mskTriggerOnPush,
            },

            ['Echo_Exit_Trigger'] =
            {
                onPush = echoExitOnPush,
                onTrigger = echoExitOnPush,
            },

            ['Man0l1_Adventurer1'] = quest:progressEvent('processEvent050_15'),
            ['Man0l1_Adventurer2'] = quest:progressEvent('processEvent050_13'),
            ['Man0l1_Adventurer3'] = quest:progressEvent('processEvent050_14'),
            ['Man0l1_Intimidating_Barracuda'] = quest:progressEvent('processEvent050_2'),
            ['Man0l1_Mannskoen'] = quest:progressEvent('processEvent050_6'),
            ['Man0l1_Nervous_Barracuda'] = quest:progressEvent('processEvent050_7'),
            ['Man0l1_Overeager_Barracuda'] = quest:progressEvent('processEvent050_8'),
            ['Man0l1_Smirking_Barracuda'] = quest:progressEvent('processEvent050_10'),
            ['Man0l1_Sophisticated_Barracuda'] = quest:progressEvent('processEvent050_9'),
            ['Man0l1_Totoruto'] = quest:progressEvent('processEvent050_4'),
            ['Merlzirn'] = quest:progressEvent('processEvent40_2'),

            onFinish =
            {
                ['processEvent030'] = completeErrandAtCharlys,
                ['processEvent035'] = function(player, npc, activeQuest)
                    activeQuest:incrementCounter(quest.counters.marauder, 1)
                    npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
                end,
                ['processEvent050'] = function(player, npc, activeQuest)
                    activeQuest:incrementCounter(quest.counters.marauder, 1)
                    npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
                    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 3)
                end,
                ['processEvent040'] = function(player, npc, activeQuest)
                    activeQuest:incrementCounter(quest.counters.marauder, 1)
                    activeQuest:updateENpcs()
                    getWorldManager():changeZone(player, nil, 0, 15, -620.000, 29.476, -70.050, 0.791, bahamut.zone.LIMSA_LOMINSA_230)
                end,
                ['processEvent060'] = function(player, npc, activeQuest)
                    activeQuest:incrementCounter(quest.counters.marauder, 1)
                    if activeQuest:getCounter(quest.counters.culinarian) == 1 then
                        announceErrandsDone(player, activeQuest)
                    end

                    quest:setFlag(activeQuest, 'LeftMaraudersGuild', true)
                    activeQuest:updateENpcs()
                    getWorldManager():warpToPublicArea(player)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 75
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Bodenolf'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent630'),
            },

            onFinish =
            {
                ['processEvent630'] = function(player, npc, activeQuest)
                    if advanceToHnaanza(player, npc, activeQuest) == 'applied' then
                        getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 4, -504.985, 42.490, 433.712, 2.350)
                    end
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 80 or prog == 85
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Man0l1_Hnaanza'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = hnaanzaOnTrigger,
            },

            ['Man0l1_Bodenolf'] = quest:progressEvent('processEvent630_9'),
            ['Man0l1_Hihine'] = quest:progressEvent('processEvent630_4'),
            ['Man0l1_Iofa'] = quest:progressEvent('processEvent630_2'),
            ['Man0l1_Joellaut'] = quest:progressEvent('processEvent630_8'),
            ['Man0l1_Mimidoa'] = quest:progressEvent('processEvent630_5'),
            ['Man0l1_Tattooed_Pirate'] = quest:progressEvent('processEvent630_7'),
            ['Man0l1_Trinne'] = quest:progressEvent('processEvent630_3'),
            ['Man0l1_Werner'] = quest:progressEvent('processEvent630_6'),

            onFinish =
            {
                ['processEvent632'] = advanceToForgeExit,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 35
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Nnmulika'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = nnmulikaOnTrigger,
            },

            onFinish =
            {
                ['processEvent600'] = function(player, npc, activeQuest)
                    if advanceToHandSignals(player, npc, activeQuest) == 'applied' then
                        getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 5)
                    end
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 48
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Nnmulika'] = quest:progressEvent('processEvent602_2'),
        },
    },

    {
        check = function(player, prog)
            return prog == 55 or prog == 60
        end,

        [bahamut.zone.LOWER_LA_NOSCEA] = quest:crowdEvent(
            { 'Man0l1_Fld1_Fearstricken_Corpse', 'Man0l1_Fld1_Glassyeyed_Corpse' },
            'processEvent610_2'),
    },

    {
        check = function(player, prog)
            return prog == 55
        end,

        [bahamut.zone.LOWER_LA_NOSCEA] =
        {
            ['Man0l1_Fld1_Windworn_Corpse'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent610'),
            },

            ['Man0l1_Fld1_Sisipu'] = quest:progressEvent('processEvent605_2'),

            onFinish =
            {
                ['processEvent610'] = advanceToSisipu,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 60
        end,

        [bahamut.zone.LOWER_LA_NOSCEA] =
        {
            ['Man0l1_Fld1_Windworn_Corpse'] = quest:progressEvent('processEvent610_2'),

            ['Man0l1_Fld1_Sisipu'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent615'),
            },

            onFinish =
            {
                ['processEvent615'] = function(player, npc, activeQuest)
                    if advanceToGuildReturn(player, npc, activeQuest) == 'applied' then
                        getWorldManager():warpToPublicArea(player, -42.000, 37.678, 155.694, -1.250)
                    end
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 65
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['FSH_Trigger'] =
            {
                onPush = quest:progressEvent('processEvent620'),
                onTrigger = quest:progressEvent('processEvent620'),
            },

            onFinish =
            {
                ['processEvent620'] = function(player, npc, activeQuest)
                    if advanceToLinkpearl(player, npc, activeQuest) == 'applied' then
                        activeQuest:newNpcLsMsg(1)
                    end
                end,
            },
        },
    },

    -- Zephyr Gate is where the escort duty is joined; phase 50 is an
    -- abandoned run restarting from the re-armed gate.
    {
        check = function(player, prog)
            return prog == 48 or prog == 50
        end,

        [bahamut.zone.LOWER_LA_NOSCEA] = zephyrGateEscortPush,
        [bahamut.zone.LIMSA_LOMINSA] = zephyrGateEscortPush,
    },

    {
        check = function(player, prog)
            return prog == 85
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Man0l1_Trigger_Armbsm'] =
            {
                onPush = quest:progressEvent('processEvent635'),
                onTrigger = quest:progressEvent('processEvent635'),
            },

            onFinish =
            {
                ['processEvent635'] = function(player, npc, activeQuest)
                    if advanceToClosingCall(player, npc, activeQuest) == 'applied' then
                        activeQuest:newNpcLsMsg(1)
                        getWorldManager():warpToPublicArea(player)
                    end
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA] = { ['Man0l1_Baderon'] = { onSpawnGraphic = bahamut.questGraphic.AVAILABLE, onTrigger = baderonArrivalOnTrigger } },
    },

    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            -- Each event aims the camera at the sellsword guarding that exit:
            -- 002 at the solicitous sellsword, 001 at the sententious one.
            ['Man0l1_Seq000_Blocker1'] =
            {
                onPush = function(player, npc, activeQuest)
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processTtrBlkNml002')
                    getWorldManager():movePlayerInZone(player, -448.171, 41.802, 172.497, 0)
                end,
            },
            ['Man0l1_Seq000_Blocker2'] =
            {
                onPush = function(player, npc, activeQuest)
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processTtrBlkNml001')
                    getWorldManager():movePlayerInZone(player, -466.673, 40.000, 200.142, 1.957)
                end,
            },
            ['Crapulous_Adventurer'] = quest:progressEvent('processEvent010_2'),
            ['Skittish_Adventurer'] = quest:progressEvent('processEvent010_3'),
            ['Duplicitous_Trader'] = quest:progressEvent('processEvent010_4'),
            ['Debonair_Pirate'] = quest:progressEvent('processEvent010_5'),
            ['Onyx_Haired_Adventurer'] = quest:progressEvent('processEvent010_6'),
            ['Relaxing_Adventurer'] = quest:progressEvent('processEvent010_7'),
            ['Mytesyn'] = quest:progressEvent('processEvent010_7'),
            ['Yshtola'] = quest:progressEvent('processEvent010_8'),
            ['Cocksure_Cockswain'] = quest:progressEvent('processEtc001'),
            ['Solicitous_Sellsword'] = quest:progressEvent('processEtc002'),
            ['Sententious_Sellsword'] = quest:progressEvent('processEtc003'),
        },
    },

    {
        check = function(player, prog)
            return prog == 40
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Man0l1_Fsh_Sisipu'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = sisipuOnTrigger,
                onEmote = sisipuOnEmote,
            },

            ['Nnmulika'] = quest:progressEvent('processEvent600_2'),
        },
    },

    {
        check = function(player, prog)
            return prog == 3 or prog == 7 or prog == 48 or prog == 70
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Baderon'] = { onTrigger = baderonOnTrigger },

            onFinish =
            {
                ['processEvent026'] = advanceToAttuned,
                ['processEvent027'] = recommendationOnFinish,
                ['processEvent027_3'] = errandsDoneOnFinish,
                ['processEvent027_4'] = errandsDoneOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 5 or prog == 6
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Baderon'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = baderonOnTrigger,
            },

            onFinish =
            {
                ['processEvent026'] = advanceToAttuned,
                ['processEvent027'] = recommendationOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 92
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Baderon'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventComplete'),
            },

            onFinish =
            {
                ['processEventComplete'] = baderonTurnInOnFinish,
            },
        },
    },
}

return quest
