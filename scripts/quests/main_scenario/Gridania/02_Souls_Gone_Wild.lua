-----------------------------------
-- Quest: Souls Gone Wild
-- Quest ID: 110006
-- Quest Actor: Man0g1
-- Wiki: https://bahamut.miraheze.org/wiki/Souls_Gone_Wild
-- Seq 0:   guild private area arrival cutscene, then talk Miounne
-- Seq 5:   attune at Camp Bentbranch
-- Seq 10:  attuned, return to Miounne
-- Seq 12:  talk to Miounne again
-- Seq 15:  visit the Leatherworkers' and Conjurers' guilds
-- Seq 40:  Botanists' guild, then talk Opyltyl
-- Seq 50:  learn the dance from the kids
-- Seq 55:  chat with the kids
-- Seq 60:  meet at White Wolf Gate
-- Seq 65:  escort duty (content instance)
-- Seq 70:  walk to the stump
-- Seq 71:  exit the stump area
-- Seq 72:  return to the Botanists' guild
-- Seq 75:  contact Miounne on the linkshell
-- Seq 80:  visit the Lancers' guild, then talk Willelda
-- Seq 85:  talk to Burchard
-- Seq 90:  talk to Burchard again
-- Seq 95:  talk to Nuala
-- Seq 100: contact Miounne on the linkshell
-- Seq 105: return to the Roost and talk to Miounne
-- Seq 106: the completion journal write
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.SOULS_GONE_WILD, 'Quest/QuestDirectorMan0g101')

quest.flags =
{
    DancedWithKid1 = 1,
    DancedWithKid2 = 2,
    DancedWithKid3 = 3,
    DancedWithKid4 = 4,
    DancedWithKid5 = 5,
    DancedWithKid6 = 6,
}

quest.rewards =
{
    -- 6000 gil + 200 exp per client quest_new_reward.csv row 110006.
    ['completion:event'] = { exp = 200, gil = 6000 },
}

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 105
end

quest.contentAreas =
{
    escort =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man0g101',
        content = 'SimpleContentMan0g101',
        contentZoneId = bahamut.zone.CENTRAL_SHROUD,
        from = 'currentArea',
    },
}

-- Each of these answers through two concrete actor placements sharing one
-- unique_id in production (Miounne's base spawn and her private-area double,
-- and likewise for the guild-hall pairs below), so one hook table serves
-- every name under a single group key.
quest.npcAliases =
{
    Miounne = { 'Miounne', 'Miounne_MasterPast_2' },
    Man0g1_Hetzkin = { 'Man0g1_Hetzkin_Fane', 'Man0g1_Hetzkin_Echo' },
    Man0g1_Soileine = { 'Man0g1_Soileine', 'Man0g1_Soileine_Echo' },
    Man0g1_Cnj_Trig = { 'Man0g1_Cnj_Trig', 'Man0g1_Cnj_Trig_2' },
}

local textId = bahamut.questText.soulsGoneWild

local leatherworkerErrand = 0 -- Leatherworkers' guild errand sub-step
local conjurerErrand = 1      -- Conjurers' guild errand sub-step

-- The linkshell narrator is a display id rather than a quest actor.
local npcLsMsgs =
{
    { textId.CAMP_BENTBRANCH_DIRECTIONS },
    { textId.PURIFICATION_RITE_DIRECTIONS, textId.LEATHERWORKERS_HINT,        textId.FOREST_DEPTHS_WARNING },
    { textId.GROWERY_SUMMONS,              textId.WOODSIN_WARNING,            textId.GROWERY_LOCATION_HINT },
    { textId.MOOGLESPEAKER_TEASE,          textId.WITHHELD_INFO_GRIPE,        textId.WOOD_WAILERS_SUMMONS, textId.WAILERS_UNDERMANNED, textId.MOOGLESPEAK_VALUE, textId.BARRACKS_NUDGE },
    { textId.WAILERS_TRUST_WARNING,        textId.ELEMENTAL_WARNING_REMINDER, textId.RETURN_TO_CANOPY },
}

-- and emote id; the mask check reads all six once the kid's flag is set.
local drillKids =
{
    Aunillie = { n = 1, animId = 8, descId = 21071 },
    Nicollaux = { n = 2, animId = 7, descId = 21061 },
    Sansa = { n = 3, animId = 5, descId = 21041 },
    Powle = { n = 4, animId = 6, descId = 21051 },
    Ryd = { n = 5, animId = 1, descId = 21001 },
    Elyn = { n = 6, animId = 22, descId = 21211 },
}

-- the journal counters they advance.
local function isConjurerDoorOpen(player, prog, activeQuest)
    return activeQuest:getCounter(conjurerErrand) == 1
end

-- A kid keeps both her icon and her emote target until she has been danced
-- with, so the two fields read one predicate.
local function newDancePendingCheck(flag)
    return function(player)
        return not quest:getFlag(player, flag)
    end
end

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            bahamut.enpcClass.VKOROLON,
            bahamut.enpcClass.WISPILY_WHISKERED_WOODWORKER,
            bahamut.enpcClass.AMIABLE_ADVENTURER,
            bahamut.enpcClass.MOROSE_MERCHANT,
            bahamut.enpcClass.NARROW_EYED_ADVENTURER,
            bahamut.enpcClass.BEAMING_ADVENTURER,
            bahamut.enpcClass.WELL_BUNDLED_ADVENTURER,
            bahamut.enpcClass.UNCONCERNED_PASSERBY,
            -- Class-wide: the registry knows this class only by its generic
            -- aliases, and the arrival blocker is its sole placement here.
            {
                enpc = bahamut.enpcClass.ULDAH_EXIT_TRIGGER,
                icon = bahamut.questIcon.HIDE,
                talk = false,
                push = true,
            },
            { enpc = bahamut.enpcClass.MIOUNNE, icon = bahamut.questIcon.MAP },
        },
    },

    [5] =
    {
        enpcs = { bahamut.enpcClass.MIOUNNE },
    },

    [10] =
    {
        enpcs = { { enpc = bahamut.enpcClass.MIOUNNE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.soulsGoneWild.MIOUNNE },
    },

    [12] =
    {
        enpcs = { { enpc = bahamut.enpcClass.MIOUNNE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.soulsGoneWild.MIOUNNE },
    },

    [15] =
    {
        enpcs =
        {
            bahamut.enpcClass.MIOUNNE,
            bahamut.enpcClass.YDA_SCENE,
            bahamut.enpcClass.PAPALYMO_SCENE,
            bahamut.enpcClass.O_APP_PESI,
            bahamut.enpcClass.INGRAM,
            bahamut.enpcClass.HETZKIN,
            bahamut.enpcClass.GUGULA,
            bahamut.enpcClass.BIDDY,
            bahamut.enpcClass.CHALLINIE,
            -- Step 0 always owes a talk. The step-1 marker serves a character with
            -- the conjurer report done and no pearl pending. A nonzero sender
            -- means some pearl is pending, not necessarily the close.
            {
                enpc = bahamut.enpcClass.HEREWARD,
                icon = bahamut.questIcon.MAP,
                when = function(player, prog, activeQuest)
                    local leatherworkStep = activeQuest:getCounter(leatherworkerErrand)
                    if leatherworkStep == 0 then
                        return true
                    end

                    return leatherworkStep == 1 and activeQuest:getCounter(conjurerErrand) >= 3 and activeQuest:getNpcLsFrom() == 0
                end,
            },
            { enpc = bahamut.enpcClass.SOILEINE, icon = bahamut.questIcon.MAP, when = function(player, prog, activeQuest) return activeQuest:getCounter(conjurerErrand) == 0 end },
            {
                enpc = bahamut.enpcClass.CNJ_TRIG,
                icon = bahamut.questIcon.HIDE,
                when = isConjurerDoorOpen,
                talk = false,
                push = isConjurerDoorOpen,
            },
            { enpc = bahamut.enpcClass.SWETHYNA, icon = bahamut.questIcon.MAP, when = function(player, prog, activeQuest) return activeQuest:getCounter(conjurerErrand) == 2 end },
        },
    },

    [40] =
    {
        enpcs =
        {
            bahamut.enpcClass.MIOUNNE,
            { enpc = bahamut.enpcClass.OPYLTYL, icon = bahamut.questIcon.MAP },
        },
    },

    [50] =
    {
        enpcs =
        {
            bahamut.enpcClass.FUFUCHA,
            { enpc = bahamut.enpcClass.OPYLTYL,   icon = bahamut.questIcon.MAP },
            { enpc = bahamut.enpcClass.AUNILLE,   icon = bahamut.questIcon.MAP, when = newDancePendingCheck('DancedWithKid1'), emote = newDancePendingCheck('DancedWithKid1') },
            { enpc = bahamut.enpcClass.NICOLLAUX, icon = bahamut.questIcon.MAP, when = newDancePendingCheck('DancedWithKid2'), emote = newDancePendingCheck('DancedWithKid2') },
            { enpc = bahamut.enpcClass.SANSA,     icon = bahamut.questIcon.MAP, when = newDancePendingCheck('DancedWithKid3'), emote = newDancePendingCheck('DancedWithKid3') },
            { enpc = bahamut.enpcClass.POWLE,     icon = bahamut.questIcon.MAP, when = newDancePendingCheck('DancedWithKid4'), emote = newDancePendingCheck('DancedWithKid4') },
            { enpc = bahamut.enpcClass.RYD,       icon = bahamut.questIcon.MAP, when = newDancePendingCheck('DancedWithKid5'), emote = newDancePendingCheck('DancedWithKid5') },
            { enpc = bahamut.enpcClass.ELYN,      icon = bahamut.questIcon.MAP, when = newDancePendingCheck('DancedWithKid6'), emote = newDancePendingCheck('DancedWithKid6') },
        },
    },

    [55] =
    {
        enpcs =
        {
            bahamut.enpcClass.AUNILLE,
            bahamut.enpcClass.NICOLLAUX,
            bahamut.enpcClass.SANSA,
            bahamut.enpcClass.POWLE,
            bahamut.enpcClass.RYD,
            bahamut.enpcClass.ELYN,
            bahamut.enpcClass.FUFUCHA,
            { enpc = bahamut.enpcClass.OPYLTYL,      icon = bahamut.questIcon.MAP },
            { enpc = bahamut.enpcClass.KIDS_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.soulsGoneWild.KID_TRIGGER },
    },

    [60] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.GATE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.soulsGoneWild.GATE_TRIGGER },
    },

    -- Phase 65 is the mid-duty phase; an abandoned run re-arms the gate so
    -- the push route can restart a fresh instance.
    [65] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.GATE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },
    },

    [70] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.STUMP_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.soulsGoneWild.STUMP_TRIGGER },
    },

    [71] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.STUMP_EXIT_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },
    },

    [72] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.BTN_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },
    },

    [80] =
    {
        enpcs =
        {
            bahamut.enpcClass.MIOUNNE,
            { enpc = bahamut.enpcClass.WILLELDA, icon = bahamut.questIcon.MAP },
        },
    },

    [85] =
    {
        enpcs =
        {
            bahamut.enpcClass.WILLELDA,
            { enpc = bahamut.enpcClass.BURCHARD, icon = bahamut.questIcon.MAP },
        },
    },

    [90] =
    {
        enpcs =
        {
            bahamut.enpcClass.TKEBBE_SCENE,
            bahamut.enpcClass.FARRIMOND,
            bahamut.enpcClass.LANGLOISIERT,
            bahamut.enpcClass.NUALA,
            bahamut.enpcClass.MANSEL,
            bahamut.enpcClass.CECILIA,
            bahamut.enpcClass.TURSTIN,
            bahamut.enpcClass.HELBHANTH,
            bahamut.enpcClass.PASDEVILLET,
            bahamut.enpcClass.JIJIMAYA,
            { enpc = bahamut.enpcClass.BURCHARD, icon = bahamut.questIcon.MAP },
        },
    },

    [95] =
    {
        enpcs =
        {
            bahamut.enpcClass.BURCHARD,
            bahamut.enpcClass.JIJIMAYA,
            bahamut.enpcClass.TKEBBE_SCENE,
            bahamut.enpcClass.FARRIMOND,
            bahamut.enpcClass.MANSEL,
            bahamut.enpcClass.CECILIA,
            { enpc = bahamut.enpcClass.NUALA, icon = bahamut.questIcon.MAP },
        },
    },

    [100] =
    {
        enpcs =
        {
            bahamut.enpcClass.NUALA,
            bahamut.enpcClass.BURCHARD,
            bahamut.enpcClass.WILLELDA,
        },
    },

    [105] =
    {
        enpcs =
        {
            bahamut.enpcClass.NUALA,
            bahamut.enpcClass.BURCHARD,
            bahamut.enpcClass.WILLELDA,
            { enpc = bahamut.enpcClass.MIOUNNE, icon = bahamut.questIcon.PLATE },
        },

        markers = { bahamut.journalMarker.soulsGoneWild.MIOUNNE },
    },
}

-- The duty completion resumes this coroutine.
local function finishEscort(player)
    return quest:transition(player,
        {
            milestone = 'escort:complete',
            prog = { from = quest:getProg(player), to = 70 },
            journal = { phase = 70 },
            cause = 'coroutineComplete',
        })
end

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.SOULS_GONE_WILD)
    if activeQuest == nil then
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'questBaseRewardSeting')

    player:endEvent()
    waitForSignal('escortComplete')

    -- Resolve the active quest again after the yield; the duty can fail and
    -- replace its quest state before the completion signal resumes this hook.
    activeQuest = player:getQuest(bahamut.quest.mainScenario.SOULS_GONE_WILD)
    if activeQuest == nil or activeQuest:getPhase() ~= 65 then
        return
    end

    wait(2)
    activeQuest = player:getQuest(bahamut.quest.mainScenario.SOULS_GONE_WILD)
    if activeQuest == nil or activeQuest:getPhase() ~= 65 then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    activeQuest = player:getQuest(bahamut.quest.mainScenario.SOULS_GONE_WILD)
    if activeQuest == nil or activeQuest:getPhase() ~= 65 then
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent180')

    -- Resolve again after the delegated event yields. Completion owns the
    -- transition only if the escort quest is still at its handoff phase.
    activeQuest = player:getQuest(bahamut.quest.mainScenario.SOULS_GONE_WILD)
    if activeQuest == nil or activeQuest:getPhase() ~= 65 then
        return
    end

    if finishEscort(player) ~= 'applied' then
        return
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 0, 15, -770.197, 23.000, -1086.209, 0.000, bahamut.zone.CENTRAL_SHROUD)
end

-- Phase 15 splits into pack 2 or pack 3 by both guild-errand counters, not
-- phase alone; the same predicate gates the errand-close advance.
local function areGuildErrandsDone(player, activeQuest)
    return activeQuest:getCounter(leatherworkerErrand) >= 1 and
        activeQuest:getCounter(conjurerErrand) >= 3
end

quest.npcLsFlow =
{
    sender = bahamut.displayName.MIOUNNE,
    packs =
    {
        [5] = npcLsMsgs[1],
        [15] = function(player, activeQuest)
            return areGuildErrandsDone(player, activeQuest) and npcLsMsgs[3] or npcLsMsgs[2]
        end,
        [40] = npcLsMsgs[3],
        [75] = npcLsMsgs[4],
        [80] = npcLsMsgs[4],
        [100] = npcLsMsgs[5],
        [105] = npcLsMsgs[5],
    },
    advances =
    {
        [15] = { to = 40, milestone = 'guild:errands', when = areGuildErrandsDone },
        [75] = { to = 80, milestone = 'linkshell:075' },
        [100] = { to = 105, milestone = 'linkshell:100' },
    },
    -- The widget yield can outlive the quest, so the handle is resolved again
    -- before the tutorial mode is closed on it; a dead handle aborts the rest
    -- of the read.
    onFirstRead = function(player, activeQuest, phase)
        if phase ~= 5 then
            return
        end

        bahamut.widgets.showTutorialSuccess(player, bahamut.uiText.NPC_LINKPEARL_SUCCESS)
        wait(3)
        activeQuest = player:getQuest(bahamut.quest.mainScenario.SOULS_GONE_WILD)
        if activeQuest == nil then
            return false
        end

        bahamut.widgets.closeTutorial(player)
        bahamut.widgets.endTutorial(player)
    end,
}

quest.onNotice = function(player, activeQuest, target)
    local phase = activeQuest:getPhase()
    if phase == 5 then
        dismissNowLoadingVeil(player, activeQuest)
        callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventTu_001')
        player:endEvent()
    else
        player:endEvent()
    end

    activeQuest:updateENpcs()
end

-- The attunement tutorial's post-warp notice needs its own director (the
-- zone change lands before the client can rejoin this quest's own),
-- forwarding straight back to quest.onNotice above.
quest.afterWarpDirector = 'AfterQuestWarpDirector'

-- The pending camp step also accepts a retouch after normal attunement.
quest.onAetheryteAttune = function(player, activeQuest, aetheryte)
    if quest:getProg(player) ~= 5 or
        player:getZoneId() ~= bahamut.zone.CENTRAL_SHROUD or
        aetheryte:getActorClassId() ~= bahamut.aetheryte.CAMP_BENTBRANCH then
        return nil
    end

    -- processEvent013 uses the non-leve lines when no tutorial leve is granted.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent013_2')
    return
    {
        milestone = 'camp:attuned',
        prog = { from = 5, to = 10 },
        journal = { phase = 10 },
        cause = 'coroutineComplete',
    }
end

quest.getJournalInformation = function(player, activeQuest)
    return 0,
        activeQuest:getCounter(leatherworkerErrand) * 5,
        activeQuest:getCounter(conjurerErrand) * 5
end

-- Hook-only advances supply their completion cause at call sites.
local sendToAttune = quest:advance('guild:arrival', { from = 0, to = 5 })
local reportAttunement = quest:advance('miounne:attuned', { from = 10, to = 12 })
local takeMiounneBriefing = quest:advance('miounne:briefing', { from = 12, to = 15 })
local startDanceDrill = quest:advance('botanists:drill', { from = 40, to = 50 })
local finishDanceDrill = quest:advance('kids:drilled', { from = 50, to = 55 })
local leaveDanceKids = quest:advance('kids:complete', { from = 55, to = 60 })
local advanceToEscort = quest:advance('escort:start', { from = 60, to = 65 })
local enterStumpArea = quest:advance('stump:entered', { to = 71 })
local leaveStumpArea = quest:advance('stump:exited', { to = 72 })
local reportToBotanists = quest:advance('botanists:return', { to = 75 })
local passWillelda = quest:advance('lancers:willelda', { from = 80, to = 85 })
local passBurchard = quest:advance('lancers:burchard', { from = 85, to = 90 })
local passBurchardAgain = quest:advance('lancers:burchard:again', { from = 90, to = 95 })
local passNuala = quest:advance('lancers:nuala', { from = 95, to = 100 })

local function miounneArrivalOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent110')
    activeQuest:newNpcLsMsg(1)
    -- The delegated scene resumes this coroutine; use coroutineComplete.
    if sendToAttune(player, 'coroutineComplete') ~= 'applied' then
        player:endEvent()
        return
    end

    player:endEvent()

    quest:kickNoticeDirector(player, { startBeforeAdd = true })

    -- sendToAttune's range-form advance refreshes ENpcs itself on apply.
    local pos = player:getPos()
    getWorldManager():changeZone(player, nil, 0, 15, pos[0], pos[1], pos[2], pos[3], bahamut.zone.GRIDANIA)
end

-- Hereward steps the leatherwork counter like Soileine steps the conjurer
-- one. Either guild may come first; the guild-errand close plays on whichever
-- talk completes the pair.
local function herewardErrandOnTrigger(player, npc, activeQuest)
    local leatherworkStep = activeQuest:getCounter(leatherworkerErrand)
    local conjurerStep = activeQuest:getCounter(conjurerErrand)

    if leatherworkStep == 0 then
        callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent120')
        activeQuest:incrementCounter(leatherworkerErrand, 1)
        bahamut.questReward.grant(player, { gil = 2000 })
        if conjurerStep >= 3 then
            callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent123')
            activeQuest:newNpcLsMsg(1)
        end

        activeQuest:updateENpcs()
    elseif leatherworkStep == 1 then
        callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent120_2')
        activeQuest:incrementCounter(leatherworkerErrand, 1)
        -- The step-1 close runs only when the conjurer report is done and no
        -- pearl is pending. A nonzero sender means a pearl is pending, not
        -- necessarily the close.
        if conjurerStep >= 3 and activeQuest:getNpcLsFrom() == 0 then
            callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent123')
            activeQuest:newNpcLsMsg(1)
        end

        -- Refresh after the branch's last delegate so the re-derive reads the
        -- counter this branch just stepped.
        activeQuest:updateENpcs()
    else
        callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent120_2')
    end
end

-- The conjurers' door only answers a push once the conjurer errand is
-- midway; otherwise it is a no-op.
local function stillgladeFaneOnPush(player, npc, activeQuest)
    if activeQuest:getCounter(conjurerErrand) ~= 1 then
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent130')
    activeQuest:incrementCounter(conjurerErrand, 1)
    player:endEvent()
    getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 0, 15, -353.050, 6.250, -1697.390, 0.774, bahamut.zone.GRIDANIA_206)
end

local function isDanceDrillComplete(player)
    for _, kid in pairs(drillKids) do
        if not quest:getFlag(player, 'DancedWithKid' .. kid.n) then
            return false
        end
    end

    return true
end

local function newDrillOnTrigger(kidName)
    local kid = drillKids[kidName]
    local notDanced = quest:progressEvent('processEvent140_' .. kid.n)
    local danced = quest:progressEvent('processEvent141_' .. kid.n)
    return function(player)
        if quest:getFlag(player, 'DancedWithKid' .. kid.n) then
            return danced
        end

        return notDanced
    end
end

local function newDrillOnEmote(kidName)
    local kid = drillKids[kidName]
    local flag = 'DancedWithKid' .. kid.n
    return function(player, npc, activeQuest)
        player:doEmote(npc.actorId, kid.animId, kid.descId)
        wait(2.5)

        if not quest:getFlag(player, flag) then
            callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent142_' .. kid.n)
            quest:setFlag(player, flag, true)
        end

        if isDanceDrillComplete(player) then
            callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent150')
            player:endEvent()
            -- The delegated scene resumes this coroutine; use coroutineComplete.
            if finishDanceDrill(player, 'coroutineComplete') ~= 'applied' then
                return
            end

            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 2, -231.474, 12.000, -1500.860, 0.730)
            return
        end

        player:endEvent()
        activeQuest:updateENpcs()
    end
end

local function drillKidsSmallTalkOnTrigger(player)
    if math.random(1, 2) == 1 then
        return quest:progressEvent('processEvent150_3')
    end

    return quest:progressEvent('processEvent150_4')
end

local function danceKidsOnPush(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent160')
    player:endEvent()
    -- The delegated scene resumes this coroutine; use coroutineComplete.
    if leaveDanceKids(player, 'coroutineComplete') ~= 'applied' then
        return
    end

    getWorldManager():changeZone(player, nil, 0, 15, -209.817, 18.000, -1477.372, 1.400, bahamut.zone.GRIDANIA_206)
end

-- The gate route below puts the adventurer into the escort duty; the waiter
-- after it closes the duty out.
local function startEscortDuty(player, activeQuest, cause)
    -- A phase-65 entry is an abandoned run restarting whose transition already
    -- ran, so only the fresh phase-60 handoff needs it.
    local needsAdvance = activeQuest:getPhase() == 60

    local contentArea = quest:createContentArea(player, 'escort')
    if contentArea == nil then
        player:endEvent()
        return
    end

    local director = contentArea:getContentDirector()
    player:addDirector(director)
    director:startDirector(false)
    player:setLoginDirector(director)

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent170')

    -- The transition records after the last park so the slice that carries it
    -- completes, instead of parking again on an already-stamped slice.
    if needsAdvance then
        advanceToEscort(player, cause)
    end

    player:endEvent()

    -- Kick must ride the warp flush. Earlier delivery corrupts the notice record.
    player:kickEvent(director, 'noticeEvent', true)

    getWorldManager():changeZoneContent(player, contentArea, -194.730, 3.540, -1021.330, -1.642, 16)
end

-- White Wolf Gate lies beyond the 206 <-> 150 seam, so the session zone is 150
-- on arrival and after the escort eject. The route is keyed under 150 and 155,
-- and 206 resolves to 155 through the base-city fallback.
local function whiteWolfGateOnPush(player, npc, activeQuest)
    local result = callClientFunction(player, 'delegateEvent', player, activeQuest, 'contentsJoinAskInBasaClass')
    if result == 1 then
        activeQuest = player:getQuest(bahamut.quest.mainScenario.SOULS_GONE_WILD)
        local phase = activeQuest and activeQuest:getPhase()
        if phase ~= 60 and phase ~= 65 then
            return true
        end

        startEscortDuty(player, activeQuest, 'coroutineComplete')
        return true
    end

    player:endEvent()
    return true
end

-- event window, before endEvent, so the client sees it there.
local function greatloamGroweryOnPush(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent185')
    bahamut.questReward.grant(player, { gil = 3000 })
    player:endEvent()
    activeQuest:newNpcLsMsg(1)
    reportToBotanists(player, 'coroutineComplete')
end

-- keeps a small-talk line with no phase change.
local function burchardOfferOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent200')
    if passBurchard(player, 'coroutineComplete') ~= 'applied' then
        player:endEvent()
        return
    end

    player:endEvent()
    getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 3, 15, 176.130, 27.500, -1581.840, -1.000, bahamut.zone.GRIDANIA_206)
end

-- A relog lands the player in public Gridania with the scene still pending, so
-- the marked public NPC re-enters the private area his scene plays in.
local function resumeLancersScene(areaLevel, x, y, z, rot)
    return function(player)
        player:endEvent()
        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', areaLevel, 15, x, y, z, rot, bahamut.zone.GRIDANIA_206)
    end
end

local function pa3BurchardOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent210')
    if passBurchardAgain(player, 'coroutineComplete') ~= 'applied' then
        player:endEvent()
        return
    end

    player:endEvent()
    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 4, 177.000, 27.500, -1581.000, 1.600)
end

-- field, resuming her delegate's coroutine before the linkshell call.
local function pa4NualaOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent220')
    player:endEvent()
    activeQuest:newNpcLsMsg(1)
    if passNuala(player, 'coroutineComplete') ~= 'applied' then
        return
    end

    getWorldManager():changeZone(player, nil, 0, 15, 176.130, 27.500, -1581.840, -1.000, bahamut.zone.GRIDANIA_206)
end

local whiteWolfGateSection =
{
    ['Man0g1_Gate_Trig'] = { onPush = whiteWolfGateOnPush },
}

local completeForMiounne = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 106 },
        journal = { phase = 106 },
    })

quest.sections =
{
    -- The escort duty starts at White Wolf Gate; phase 65 is an abandoned
    -- run restarting from the re-armed gate.
    {
        check = function(player, prog)
            return prog == 60 or prog == 65
        end,

        [bahamut.zone.GRIDANIA] = whiteWolfGateSection,
        [bahamut.zone.CENTRAL_SHROUD] = whiteWolfGateSection,
    },

    {
        check = function(player, prog)
            return prog == 15
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Man0g1_Hetzkin'] = quest:progressEvent('processEvent130_2'),
            ['Man0g1_Biddy_Echo'] = quest:progressEvent('processEvent130_2'),
            ['Man0g1_Challinie_Echo'] = quest:progressEvent('processEvent130_8'),
            ['Man0g1_Gugula_Echo'] = quest:progressEvent('processEvent130_6'),
            ['Man0g1_Ingram_Echo'] = quest:progressEvent('processEvent130_7'),
            ['Man0g1_Papalymo_Echo'] = quest:progressEvent('processEvent130_5'),
            ['Man0g1_Yda_Echo'] = quest:progressEvent('processEvent130_4'),
            ['Man0g1_Soileine'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    local conjurerStep = activeQuest:getCounter(conjurerErrand)
                    if conjurerStep == 0 then
                        return quest:progressEvent('processEvent125')
                    elseif conjurerStep == 1 or conjurerStep == 2 then
                        return quest:progressEvent('processEvent125_2')
                    end
                end,
            },
            ['Man0g1_Oapppesi_Echo'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    if activeQuest:getCounter(conjurerErrand) == 1 then
                        return quest:progressEvent('processEvent130')
                    end

                    return quest:progressEvent('processEvent130_3')
                end,
            },
            ['Man0g1_Swethyna_Echo'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    -- Later talks replay the report, and its finish still leaves the echo.
                    if activeQuest:getCounter(conjurerErrand) < 2 then
                        return nil
                    end

                    if activeQuest:getCounter(leatherworkerErrand) == 0 then
                        return quest:progressEvent('processEvent135')
                    end

                    return quest:progressEvent('processEvent136')
                end,
            },
            ['Hereward'] = { onTrigger = herewardErrandOnTrigger },

            ['Man0g1_Cnj_Trig'] = { onPush = stillgladeFaneOnPush },

            onFinish =
            {
                ['processEvent125'] = function(player, npc, activeQuest)
                    activeQuest:incrementCounter(conjurerErrand, 1)
                end,
                -- Oapppesi's talk shares this scene id with the conjurers' door, which
                -- delegates and advances synchronously in its own onPush instead.
                ['processEvent130'] = function(player, npc, activeQuest)
                    activeQuest:incrementCounter(conjurerErrand, 1)
                end,
                -- The client ends 135 and 136 with a fade that waits for a warp, so a
                -- replay warps too. Only the first report steps the counter.
                -- The leatherwork errand is still owed after 135, so no pearl message.
                ['processEvent135'] = function(player, npc, activeQuest)
                    if activeQuest:getCounter(conjurerErrand) == 2 then
                        activeQuest:setCounter(conjurerErrand, 3)
                    end

                    getWorldManager():changeZone(player, nil, 0, 15, -350.000, 6.250, -1690.000, -2.400, bahamut.zone.GRIDANIA_206)
                end,
                ['processEvent136'] = function(player, npc, activeQuest)
                    if activeQuest:getCounter(conjurerErrand) == 2 then
                        activeQuest:setCounter(conjurerErrand, 3)
                        activeQuest:newNpcLsMsg(1)
                    end

                    getWorldManager():changeZone(player, nil, 0, 15, -350.000, 6.250, -1690.000, -2.400, bahamut.zone.GRIDANIA_206)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 70
        end,

        [bahamut.zone.CENTRAL_SHROUD] =
        {
            ['Man0g1_Stump_Trig'] =
            {
                onPush = function(player, npc, activeQuest)
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent181')
                    player:endEvent()
                    if enterStumpArea(player, 'coroutineComplete') ~= 'applied' then
                        return
                    end

                    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 1, -756.770, 22.770, -1092.330, 2.400)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 71
        end,

        [bahamut.zone.CENTRAL_SHROUD] =
        {
            ['Man0g1_Stump_Exit_Trig'] =
            {
                onPush = function(player, npc, activeQuest)
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent182')
                    player:endEvent()
                    if leaveStumpArea(player, 'coroutineComplete') ~= 'applied' then
                        return
                    end

                    getWorldManager():changeZone(player, nil, 0, 15, -185.000, 6.000, -962.000, -3.000, bahamut.zone.GRIDANIA)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 72
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Man0g1_Btn_Trig'] = { onPush = greatloamGroweryOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.GRIDANIA] =
        {
            -- The base-layer spawn and the private-area double share one unique_id in
            -- production; the declared Miounne alias group (quest.npcAliases) is what
            -- reaches both from this one handler.
            ['Miounne'] = { onTrigger = miounneArrivalOnTrigger, mandatory = true },
            ['Man0g1_Seq000_Blocker1'] =
            {
                onPush = function(player, npc, activeQuest)
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processTtrBlkNml001')
                    -- Return point inside the Roost; retail coordinates are unrecovered.
                    getWorldManager():movePlayerInZone(player, 74.396, 4.034, -1207.892, -1.569)
                end,
            },
            ['Amiable_Adventurer'] = quest:progressEvent('processEvent100_3'),
            ['Beaming_Adventurer'] = quest:progressEvent('processEvent100_6'),
            ['Morose_Merchant'] = quest:progressEvent('processEvent100_2'),
            ['Narrow_Eyed_Adventurer'] = quest:progressEvent('processEvent100_7'),
            ['Unconcerned_Passerby'] = quest:progressEvent('processEvent100_9'),
            ['Well_Bundled_Adventurer'] = quest:progressEvent('processEvent100_4'),
            ['Wispily_Whiskered_Woodworker'] = quest:progressEvent('processEvent100_8'),
        },
    },


    -- Miounne's line declares the active tier so it outranks a same-name
    -- side-quest route on this actor.
    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Miounne'] = quest:progressEvent('processEvent110_2'),
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Miounne'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent114')
                    reportAttunement(player, 'coroutineComplete')
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 12
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Miounne'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent115')
                    activeQuest:newNpcLsMsg(1)
                    takeMiounneBriefing(player, 'coroutineComplete')
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 15
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Miounne'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    if activeQuest:getCounter(conjurerErrand) >= 3 then
                        return quest:progressEvent('processEvent135_2')
                    end

                    return quest:progressEvent('processEvent115_2')
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 105
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Miounne'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventComplete'),
            },

            onFinish =
            {
                ['processEventComplete'] = function(player, npc, activeQuest)
                    -- Prog only advances from a completed slice: fire the reward
                    -- dialog's park before the transition records completion:event.
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
                    if completeForMiounne(player, npc, activeQuest) == 'applied' then
                        player:completeQuest(bahamut.quest.mainScenario.SOULS_GONE_WILD)
                    end
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 50
        end,

        -- The drill and chat kids use their unsuffixed production spawn names,
        -- unlike Miounne's alias group, which covers a distinct private-area placement.
        [bahamut.zone.GRIDANIA] =
        {
            ['Man0g1_Aunillie_Drill'] = { onTrigger = newDrillOnTrigger('Aunillie'), onEmote = newDrillOnEmote('Aunillie') },
            ['Man0g1_Nicollaux_Drill'] = { onTrigger = newDrillOnTrigger('Nicollaux'), onEmote = newDrillOnEmote('Nicollaux') },
            ['Man0g1_Sansa_Drill'] = { onTrigger = newDrillOnTrigger('Sansa'), onEmote = newDrillOnEmote('Sansa') },
            ['Man0g1_Powle_Drill'] = { onTrigger = newDrillOnTrigger('Powle'), onEmote = newDrillOnEmote('Powle') },
            ['Man0g1_Ryd_Drill'] = { onTrigger = newDrillOnTrigger('Ryd'), onEmote = newDrillOnEmote('Ryd') },
            ['Man0g1_Elyn_Drill'] = { onTrigger = newDrillOnTrigger('Elyn'), onEmote = newDrillOnEmote('Elyn') },
            ['Man0g1_Fufucha_Drill'] = quest:progressEvent('processEvent140_10'),
            -- Opyltyl repeats her drill-in-progress reminder with no phase change while
            -- the drill runs, warping into the private area at that seq's own index.
            ['Opyltyl'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent1000_3')
                    player:endEvent()
                    getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 1, 15, -223.792, 12.000, -1498.369, -1.740, bahamut.zone.GRIDANIA_206)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 55
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Man0g1_Aunillie_Chat'] = { onTrigger = drillKidsSmallTalkOnTrigger },
            ['Man0g1_Nicollaux_Chat'] = { onTrigger = drillKidsSmallTalkOnTrigger },
            ['Man0g1_Sansa_Chat'] = { onTrigger = drillKidsSmallTalkOnTrigger },
            ['Man0g1_Powle_Chat'] = { onTrigger = drillKidsSmallTalkOnTrigger },
            ['Man0g1_Ryd_Chat'] = { onTrigger = drillKidsSmallTalkOnTrigger },
            ['Man0g1_Elyn_Chat'] = { onTrigger = drillKidsSmallTalkOnTrigger },
            ['Man0g1_Fufucha_Chat'] = quest:progressEvent('processEvent150_2'),
            ['Man0g1_Kids_Trig'] = { onPush = danceKidsOnPush },
            ['Opyltyl'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent1000_3')
                    player:endEvent()
                    getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 2, 15, -231.474, 12.000, -1500.860, 0.730, bahamut.zone.GRIDANIA_206)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 90
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Burchard'] = { onTrigger = resumeLancersScene(3, 176.130, 27.500, -1581.840, -1.000) },
            ['Man0g1_Pa3_Burchard'] = { onTrigger = pa3BurchardOnTrigger },
            ['Man0g1_Pa3_Cecilia'] = quest:progressEvent('processEvent200_8'),
            ['Man0g1_Pa3_Farrimond'] = quest:progressEvent('processEvent200_4'),
            ['Man0g1_Pa3_Helbhanth'] = quest:progressEvent('processEvent200_10'),
            ['Man0g1_Pa3_Jijimaya'] = quest:progressEvent('processEvent200_6'),
            ['Man0g1_Pa3_Langloisiert'] = quest:progressEvent('processEvent200_7'),
            ['Man0g1_Pa3_Mansel'] = quest:progressEvent('processEvent200_5'),
            ['Man0g1_Pa3_Nuala'] = quest:progressEvent('processEvent200_2'),
            ['Man0g1_Pa3_Pasdevillet'] = quest:progressEvent('processEvent200_11'),
            ['Man0g1_Pa3_Tkebbe'] = quest:progressEvent('processEvent200_3'),
            ['Man0g1_Pa3_Turstin'] = quest:progressEvent('processEvent200_9'),
        },
    },

    {
        check = function(player, prog)
            return prog == 95
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Nuala'] = { onTrigger = resumeLancersScene(4, 177.000, 27.500, -1581.000, 1.600) },
            ['Man0g1_Pa4_Burchard'] = quest:progressEvent('processEvent210_2'),
            ['Man0g1_Pa4_Cecilia'] = quest:progressEvent('processEvent200_8'),
            ['Man0g1_Pa4_Farrimond'] = quest:progressEvent('processEvent200_4'),
            ['Man0g1_Pa4_Jijimaya'] = quest:progressEvent('processEvent200_6'),
            ['Man0g1_Pa4_Mansel'] = quest:progressEvent('processEvent200_5'),
            ['Man0g1_Pa4_Nuala'] = { onTrigger = pa4NualaOnTrigger },
            ['Man0g1_Pa4_Tkebbe'] = quest:progressEvent('processEvent200_3'),
        },
    },

    {
        check = function(player, prog)
            return prog == 40
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Opyltyl'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent140')
                    if startDanceDrill(player, 'coroutineComplete') ~= 'applied' then
                        player:endEvent()
                        return
                    end

                    player:endEvent()
                    getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 1, 15, -223.792, 12.000, -1498.369, -1.740, bahamut.zone.GRIDANIA_206)
                end,
            },
            ['Miounne'] = quest:progressEvent('processEvent137_2'),
        },
    },

    {
        check = function(player, prog)
            return prog == 80
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Willelda'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent190')
                    passWillelda(player, 'coroutineComplete')
                end,
            },
            ['Miounne'] = quest:progressEvent('processEvent185_2'),
        },
    },

    {
        check = function(player, prog)
            return prog == 85
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Burchard'] = { onTrigger = burchardOfferOnTrigger },
            ['Willelda'] = { onTrigger = quest:progressEvent('processEvent190_2') },
        },
    },

    {
        check = function(player, prog)
            return prog == 100 or prog == 105
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Nuala'] = { onTrigger = quest:progressEvent('processEvent1000_5') },
            ['Burchard'] = { onTrigger = quest:progressEvent('processEvent220_3') },
            ['Willelda'] = { onTrigger = quest:progressEvent('processEvent220_2') },
        },
    },
}

return quest
