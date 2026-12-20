-----------------------------------
-- Quest: Lord Errant
-- Quest ID: 110017
-- Quest Actor: Man308
-- Wiki: https://bahamut.miraheze.org/wiki/Lord_Errant
-- Seq 0: the companion's pearl and the Gold Court offer; the journal sits at phase 1
-- Seq 5: accepted; the Paglth'an gate; journal phase 0
-- Seq 10: the gate scene seen; the southwest approach
-- Seq 15: the cell: both prisoners, the companion, then the cave exit
-- Seq 25: the Bowl of Embers duty: the summoning, the tempered captives, then the Amalj'aa wave
-- Seq 35: the return to the Waking Sands and Tataru's report
-- Seq 36: the completion transition inside the reward notice
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.LORD_ERRANT, 'Quest/QuestDirectorMan30801')

quest.flags =
{
    CloudyTalked = 0,
    EmotionlessTalked = 1,
    CompanionBriefed = 2,
    RitualSeen = 3,
    BowlWon = 4,
    RewardSceneSeen = 5,
    ParleyTutorialSeen = 6,
    ParleyWinSeen = 7,
    ParleyUnlockShown = 8,
    MaidIntroduced = 9,
    ElezenIntroduced = 10,
    MidlanderIntroduced = 11,
    MaidSettled = 12,
    ElezenSettled = 13,
    MidlanderSettled = 14,
    -- The Bowl tick raises this once every captive pair is settled; the wave follows.
    CaptivesStopped = 15,
}

quest.counters =
{
    -- The Bowl tick counts the hostiles that lost the will to fight; no journal row reads it.
    captivesSubdued = 0,
}

quest.rewards =
{
    -- 32500 exp per xivl-captures:studies/elemen-quest-rewards-walkthroughs/
    -- derived/quest-exp-rewards.csv:18 and 114000 gil per the client's
    -- quest_new_reward.csv row 110017; retail prints gil, the completion line, then exp
    -- and no linkpearl (5bcdxpR9cIs 00:25:52).
    ['completion:event'] = { exp = 32500, gil = 114000 },
}

-- Forever Taken's payout grants this quest, so no offer consults this.
quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.FOREVER_TAKEN)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 35
end

-- No area names a source: each is created from the player's zone, so the cell
-- (zone 174) and the Bowl (zone 240) are reachable from inside another content.
quest.contentAreas =
{
    goldCourt =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man30801',
        content = 'SimpleContentMan30801',
        contentZoneId = bahamut.zone.ULDAH_209,
    },
    cell =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man30802',
        content = 'SimpleContentMan30802',
        contentZoneId = bahamut.zone.SOUTHERN_THANALAN,
        director = 'Quest/QuestDirectorEventMan30801',
    },
    bowl =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man30803',
        content = 'SimpleContentMan30803',
        contentZoneId = bahamut.zone.THE_BOWL_OF_EMBERS,
        director = 'Quest/QuestDirectorEventMan30802',
    },
}

-- Tataru's public spawn and the two past copies of the Sands share the report route.
quest.npcAliases =
{
    Tataru = { 'Merchward_Tataru', 'Man206_Ws_Tataru', 'Man300_Ws_Tataru' },
}

local textId = bahamut.questText.lordErrant

-- The Gold Court trigger's own spawn row 3072 (sql/actor_spawn_locations.sql, class
-- 1090187): the content lands on it. The row carries no facing.
local goldCourtEntry = { x = -147.633, y = 198.000, z = 160.064, rot = 0.000 }

-- The man30810 PC record 2 (xivl-decomp:docs/resource/man308-scene-actor-records.md).
local cellEntry = { x = 1000.714, y = 308.565, z = 985.779, rot = 1.541 }

-- Beside the arena center (2534.000, 249.500, 2214.000), a calibration.
local bowlEntry = { x = 2533.785, y = 249.349, z = 2213.483, rot = -1.758 }

-- The man30890 PC record: the open canyon near the gates after the release
-- (xivl-decomp:docs/resource/man308-scene-actor-records.md).
local gatesLanding = { x = 1217.650, y = 311.707, z = 776.001, rot = -0.931 }

-- The Sands exit door's street landing; retail lands the report on a public Ul'dah street
-- (BaY6LiLrvWw 00:14:14, 5bcdxpR9cIs 00:25:52).
local uldahStreet = { x = -216.520, y = 190.000, z = 30.500, rot = 2.320 }

-- 51050 "Target [$E8(2)] and select Parley from the interaction menu."
local parleyTargetMessageId = 51050

-- The Bowl tick raises this when every captive pair is settled; the content
-- script keeps the same literal.
local captivesStoppedSignal = 'man308CaptivesStopped'

-- NegotiationCommand raises one name per outcome; the settle flag names the captive.
local parleyWonSignal = 'parley:won'

-- The Sands crowd after the Bowl (man308 rows 600-622); Long-legged Lady's 090_13
-- has no zone 181 spawn.
local sandsReturnChatter =
{
    [bahamut.enpcClass.SERANELIEN] = 'processEvent090_1',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent090_2',
    [bahamut.enpcClass.GODFREY] = 'processEvent090_3',
    [bahamut.enpcClass.FENANA] = 'processEvent090_4',
    [bahamut.enpcClass.NONORU] = 'processEvent090_5',
    [bahamut.enpcClass.SATZFLOH] = 'processEvent090_6',
    [bahamut.enpcClass.PERCEVAINS] = 'processEvent090_7',
    [bahamut.enpcClass.UNA_TAYUUN] = 'processEvent090_8',
    [bahamut.enpcClass.TROUBLED_TRADER] = 'processEvent090_9',
    [bahamut.enpcClass.BURLY_VOICED_BRUTE] = 'processEvent090_10',
    [bahamut.enpcClass.NONCHALANT_GOLDSMITH] = 'processEvent090_11',
    [bahamut.enpcClass.SOIL_SCENTED_BOTANIST] = 'processEvent090_12',
    [bahamut.enpcClass.STERN_FACED_SEA_WOLF] = 'processEvent090_14',
}

-- Keyed by journal phase: Prog 35 is journal 20.
local chatterByPhase =
{
    [20] = sandsReturnChatter,
}

local sandsReturnCrowd =
{
    bahamut.enpcClass.SERANELIEN,
    bahamut.enpcClass.SAHJA_ZHWAN,
    bahamut.enpcClass.GODFREY,
    bahamut.enpcClass.FENANA,
    bahamut.enpcClass.NONORU,
    bahamut.enpcClass.SATZFLOH,
    bahamut.enpcClass.PERCEVAINS,
    bahamut.enpcClass.UNA_TAYUUN,
    bahamut.enpcClass.TROUBLED_TRADER,
    bahamut.enpcClass.BURLY_VOICED_BRUTE,
    bahamut.enpcClass.NONCHALANT_GOLDSMITH,
    bahamut.enpcClass.SOIL_SCENTED_BOTANIST,
    bahamut.enpcClass.STERN_FACED_SEA_WOLF,
}

-- Rows 1401, 1501, 1601, 1701, 1801, 1901, 2001 and 5301 of xtx/negotiationTable all
-- read "Lord Errant"; the race-to-row choice is server policy.
local temperedCaptives =
{
    [bahamut.enpcClass.TEMPERED_LALAFELL_MAID] =
    {
        uniqueId = 'Man308_Tempered_Lalafell_Maid',
        displayNameId = bahamut.displayName.TEMPERED_LALAFELL_MAID,
        introducedFlag = 'MaidIntroduced',
        settledFlag = 'MaidSettled',
        negotiationRow = 1601,
    },
    [bahamut.enpcClass.TEMPERED_ELEZEN] =
    {
        uniqueId = 'Man308_Tempered_Elezen',
        displayNameId = bahamut.displayName.TEMPERED_ELEZEN,
        introducedFlag = 'ElezenIntroduced',
        settledFlag = 'ElezenSettled',
        negotiationRow = 1501,
    },
    [bahamut.enpcClass.TEMPERED_MIDLANDER] =
    {
        uniqueId = 'Man308_Tempered_Midlander',
        displayNameId = bahamut.displayName.TEMPERED_MIDLANDER,
        introducedFlag = 'MidlanderIntroduced',
        settledFlag = 'MidlanderSettled',
        negotiationRow = 1401,
    },
}

-- The retail boards show the six crystals, gil, Ul'dahn history and the player's
-- own class (FKfZzY_V99o, EaqSFHsk1gE, BaY6LiLrvWw).
local captiveTopics =
{
    bahamut.parley.topic.ULDAHN_HISTORY,
    bahamut.parley.topic.GIL,
    bahamut.parley.topic.FIRE_CRYSTAL,
    bahamut.parley.topic.ICE_CRYSTAL,
    bahamut.parley.topic.WIND_CRYSTAL,
    bahamut.parley.topic.EARTH_CRYSTAL,
    bahamut.parley.topic.LIGHTNING_CRYSTAL,
    bahamut.parley.topic.WATER_CRYSTAL,
}

-- Below the level the Gold Court trigger keeps its circle dark and inert.
local isLevelMet = quest:levelGate()

local isInWakingSands = quest:inZone(bahamut.zone.MERCHANTS_WARD)
local isOutOfWakingSands = quest:outOfZone(bahamut.zone.MERCHANTS_WARD)

local isCloudyEyedPrisonerMarked = quest:flagCheck(nil, 'CloudyTalked')
local isEmotionlessPrisonerMarked = quest:flagCheck(nil, 'EmotionlessTalked')

local function isCellCompanionMarked(player, prog, activeQuest)
    return quest:getFlag(activeQuest, 'CloudyTalked') and quest:getFlag(activeQuest, 'EmotionlessTalked') and
        not quest:getFlag(activeQuest, 'CompanionBriefed')
end

local isCaveExitMarked = quest:flagCheck('CompanionBriefed')

quest.phases =
{
    -- Prog 0, the holder: journal 1 renders no current objective, and the client
    -- ships no 110017 marker at the Gold Court, so the trigger's "!" is the only cue.
    [1] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.GOLD_COURT_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = isLevelMet, when = isLevelMet },
        },
    },

    -- Prog 5: accepted, bound for the Paglth'an gate.
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.PAGLTHAN_GATE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.lordErrant.PAGLTHAN_GATE },
    },

    [5] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.lordErrant.PAGLTHAN_APPROACH },
    },

    -- The cave exit spawns on the approach trigger class; the public row stays
    -- open so a relog that dropped the cell relaunches it.
    [10] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.CLOUDY_EYED_PRISONER,      icon = bahamut.questIcon.MAP,  when = isCloudyEyedPrisonerMarked },
            { enpc = bahamut.enpcClass.EMOTIONLESS_PRISONER,      icon = bahamut.questIcon.MAP,  when = isEmotionlessPrisonerMarked },
            { enpc = bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false,                      push = true },
        },

        markers =
        {
            { marker = bahamut.journalMarker.lordErrant.CLOUDY_EYED_PRISONER, when = isCloudyEyedPrisonerMarked },
            { marker = bahamut.journalMarker.lordErrant.EMOTIONLESS_PRISONER, when = isEmotionlessPrisonerMarked },
            { marker = bahamut.journalMarker.lordErrant.PATH_COMPANION,       when = isCellCompanionMarked },
            { marker = bahamut.journalMarker.lordErrant.CAVE_EXIT,            when = isCaveExitMarked },
        },
    },

    -- Prog 25: a failed or dropped Bowl relaunches from the approach.
    [15] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },
    },

    [20] =
    {
        -- The engine-hook route answers only the classes a phase declares, so every
        -- speaker needs a row.
        enpcs = quest:appendEnpcs(
            {
                { enpc = bahamut.enpcClass.TATARU, icon = bahamut.questIcon.PLATE },
            }, sandsReturnCrowd, {}),

        -- The client ships no 110017 Sands marker, so Fade to White's Tataru row is reused.
        markers =
        {
            { marker = bahamut.journalMarker.lordErrant.ULDAH_MARKET_ENTRANCE, when = isOutOfWakingSands },
            { marker = bahamut.journalMarker.fadeToWhite.TATARU,               when = isInWakingSands },
        },
    },
}

-- Row 110017 keys its text on journal phases 0, 5, 10 and 20, so the journal
-- trails the Prog from the gate on (xtx_quest.csv row 110017 column 14).
local journalByProg = { [0] = 1, [5] = 0, [10] = 5, [15] = 10, [25] = 15, [35] = 20, [36] = 20 }
quest.journalByProg = journalByProg

quest.onStart = function(player, activeQuest)
    -- End the routed event before the transition, so a rejected transition
    -- can never strand the client inside the scene.
    player:endEvent()
    -- addQuest adds no row when every scenario slot is taken.
    if activeQuest == nil then
        return
    end

    local result = quest:transition(player,
        {
            milestone = 'quest:start',
            prog = { from = quest:getProg(player), to = 0 },
            -- Row 110017 tests phases 0, 5, 10-19 and 20, so 1 renders no current objective.
            journal = { phase = 1 },
            -- onStart runs on the resume of Forever Taken's after-warp notice.
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(activeQuest)
    end

    -- The companion's call (man308 rows 635-643) arms once per grant and never advances.
    activeQuest:newNpcLsMsg(bahamut.npcLinkshell.PATH_OF_THE_TWELVE)
end

-- The approach is the duty door: the first push plays the capture and opens the
-- cell, a later public push relaunches whichever content a relog or a failure dropped.
local function paglthanApproachOnPush(player, activeQuest, sequence)
    if quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 then
        player:endEvent()
        return
    end

    if sequence == 10 then
        -- Retail binds the capture scene as its own instance and releases it before the
        -- cell's lines (AhNcd5p6mUo 00:01:50, 5bcdxpR9cIs 00:05:14-00:05:24).
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE, bahamut.messageType.SYSTEM)
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.BOUND_BY_DUTY, bahamut.messageType.SYSTEM)
        -- The companion tuple rides pES to pE90 as A3..A7; pE10 and pE50 take one trailing value.
        -- pE10's trailing false keeps the after-warp fade-in.
        quest:delegateCompanion(player, activeQuest, 'pE10', false)
        player:endEvent()
        if quest:advanceTo(player, 15, 'paglthan:captured') ~= 'applied' then
            return
        end

        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
        quest:enterContent(player, 'cell', cellEntry)
    elseif sequence == 15 then
        player:endEvent()
        activeQuest:nextPhase(10)
        quest:enterContent(player, 'cell', cellEntry)
    else
        -- The duty restarts whole: the content resets the captive flags on create.
        player:endEvent()
        activeQuest:nextPhase(journalByProg[25])
        quest:enterContent(player, 'bowl', bowlEntry)
    end
end

-- Heading outside asks the duty question; Darabb Teh's "Come." then the journal
-- line, the unbind and the Bowl (5bcdxpR9cIs 00:05:59-00:06:09).
local function caveExitOnPush(player, activeQuest)
    if not quest:getFlag(activeQuest, 'CompanionBriefed') or
        quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 then
        player:endEvent()
        return
    end

    quest:delegateCompanion(player, activeQuest, 'pE30')
    player:endEvent()
    if quest:advanceTo(player, 25, 'cell:ritual') ~= 'applied' then
        return
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:getZone():contentFinished()
    quest:enterContent(player, 'bowl', bowlEntry)
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()

    if classId == bahamut.enpcClass.GOLD_COURT_TRIGGER and sequence == 0 and isLevelMet(player) then
        player:endEvent()
        quest:enterContent(player, 'goldCourt', goldCourtEntry)
        return
    elseif classId == bahamut.enpcClass.PAGLTHAN_GATE_TRIGGER and sequence == 5 then
        quest:delegateCompanion(player, activeQuest, 'pE01')
        player:endEvent()
        quest:advanceTo(player, 10, 'paglthan:gate')
        return
    elseif classId == bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER then
        if player:getPrivateArea() == nil then
            paglthanApproachOnPush(player, activeQuest, sequence)
            return
        elseif sequence == 15 then
            caveExitOnPush(player, activeQuest)
            return
        end
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

quest.onTalk = function(player, activeQuest, npc)
    local classId = npc:getActorClassId()

    if classId == bahamut.enpcClass.TATARU then
        if quest:getProg(player) == 35 and not quest:getFlag(activeQuest, 'RewardSceneSeen') then
            -- man30900 fades in only after a warp, so the report rides the after-warp
            -- director out to Ul'dah and quest.onNotice pays as it lands.
            quest:companionReport(player, activeQuest, 'pE90', uldahStreet)
            return
        end
    else
        quest:delegateChatter(player, activeQuest, classId, chatterByPhase[activeQuest:getPhase()])
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- Tataru lists "Lord Errant" beside her reselect topic only at the report.
quest.isTalkTopicOffered = function(player, activeQuest, npc)
    return npc:getActorClassId() ~= bahamut.enpcClass.TATARU or quest:getProg(player) == 35
end

-- Hand written rather than declared: the read quest.npcLsFlow synthesizes is
-- gated on linkshell 1, and the Path of the Twelve is its own linkshell row.
quest.onNpcLS = function(player, activeQuest, from, msgStep)
    if from == bahamut.npcLinkshell.PATH_OF_THE_TWELVE and quest:getProg(player) == 0 then
        -- Rows 635-643 are the pack in pES order (rows 330-338); the nickname is string parameter 1.
        player:sendGameMessageCustomSender(activeQuest,
            -- The companion's nine-row packs are addressed by personality position. Retail's
            -- Roegadyn male (7) reads position 8 and its Miqo'te female (8) position 7
            -- (UH2BGX1SBds 00:07:57.080, pwZtrzwEMVY 00:03:44.767).
            textId.THERE_SOMETHING_WISH_SPEAK_ABOUT + bahamut.companion.packPosition(player:getSNpcPersonality()) - 1,
            bahamut.messageType.NPC_LINKSHELL, player:getSNpcNickname())
        activeQuest:endOfNpcLsMsgs()
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- Journal parameter 3 swaps row 220 for 221 once the summoning is seen (xtx_quest.csv
-- row 110017 column 14). Parameter 6 is the companion's nickname the rows read.
quest.getJournalInformation = function(player, activeQuest)
    return 0, quest:getFlag(activeQuest, 'RitualSeen') and 1 or 0, 0, 0, 0, player:getSNpcNickname()
end

-- Every park can outlive its handle, so each waiter step resolves the quest
-- again and stops unless the Bowl duty is still the live phase.
local function refreshDutyQuest(player)
    return quest:getActiveAt(player, 25)
end

-- The captive phase holds the settle raise and the Parley win, the Amalj'aa
-- phase the duty win alone. Both share Prog 25 so a retry replays the whole duty.
local function waitForDutySignal(player, activeQuest)
    if not quest:getFlag(activeQuest, 'CaptivesStopped') then
        return waitForSignalOr(captivesStoppedSignal, parleyWonSignal)
    end

    return waitForSignal(bahamut.instance.outcomes.SimpleContentMan30803.winSignal)
end

-- The summoning (man40640 then man30850) and the turning (man30860) play on the
-- landing, before the Bowl tick opens the captive phase on RitualSeen
-- (5bcdxpR9cIs 00:10:16-00:10:31). This coroutine parks again, so it only marks
-- the scenes seen.
local function playRitual(player)
    local activeQuest = refreshDutyQuest(player)
    if activeQuest == nil then
        return
    end

    -- pE50's trailing true keeps the default fade.
    quest:delegateCompanion(player, activeQuest, 'pE50', true)
    activeQuest = refreshDutyQuest(player)
    if activeQuest == nil then
        return
    end

    quest:delegateCompanion(player, activeQuest, 'pE60')
    activeQuest = refreshDutyQuest(player)
    if activeQuest ~= nil then
        quest:setFlag(activeQuest, 'RitualSeen', true)
    end
end

-- Retail plays man30880 and man30890 inside the duty and warps after them, so
-- the release rides no after-warp director (BaY6LiLrvWw 00:07:24-00:11:15).
local function finishBowl(player, actor)
    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    local activeQuest = refreshDutyQuest(player)
    if activeQuest == nil then
        return
    end

    quest:delegateCompanion(player, activeQuest, 'pE80')
    activeQuest = refreshDutyQuest(player)
    if activeQuest == nil then
        return
    end

    local result = quest:transition(player,
        {
            milestone = 'bowl:won',
            prog = { from = 25, to = 35 },
            journal = { phase = 20 },
            cause = 'coroutineComplete',
        })
    if result ~= 'applied' then
        return
    end

    quest:setFlag(activeQuest, 'BowlWon', true)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, gatesLanding.x, gatesLanding.y, gatesLanding.z, gatesLanding.rot, bahamut.zone.SOUTHERN_THANALAN)
end

-- The content director's notice arms the loading veil; questBaseRewardSeting lifts it.
-- The Gold Court and the cell only derive their rows; the Bowl parks as the duty waiter.
quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.LORD_ERRANT)
    if activeQuest == nil then
        return
    end

    dismissNowLoadingVeil(player, activeQuest)
    local area = player:getPrivateArea()
    if area == nil or area.name ~= quest.contentAreas.bowl.content then
        player:endEvent()
        activeQuest = player:getQuest(bahamut.quest.mainScenario.LORD_ERRANT)
        if activeQuest ~= nil then
            -- The content group skips the zone-in derive, so the rows are derived here.
            activeQuest:updateENpcs()
        end

        return
    end

    if quest:getProg(player) == 25 and not quest:getFlag(activeQuest, 'RitualSeen') then
        playRitual(player)
    end

    player:endEvent()

    activeQuest = refreshDutyQuest(player)
    if activeQuest == nil then
        return
    end

    activeQuest:updateENpcs()

    -- A parked waiter cannot advance the Prog, so the content tick owns the
    -- captive flags and this loop only re-derives the rows until the win.
    while true do
        local fired = waitForDutySignal(player, activeQuest)
        activeQuest = refreshDutyQuest(player)
        if activeQuest == nil then
            return
        end

        if fired == parleyWonSignal or fired == captivesStoppedSignal then
            activeQuest:updateENpcs()
        else
            finishBowl(player, actor)
            return
        end
    end
end

-- Retail accepts inside pES, with the quest window mid-scene; the player stays
-- where they stood when the bind drops (5bcdxpR9cIs 00:01:03-00:01:53).
local function goldCourtCompanionOnTrigger(player, npc, activeQuest)
    local answer = quest:delegateCompanion(player, activeQuest, 'pES')
    if answer ~= 1 and answer ~= true then
        player:endEvent()
        return
    end

    player:endEvent()
    local result = quest:transition(player,
        {
            milestone = 'goldcourt:accept',
            prog = { from = 0, to = 5 },
            journal = { phase = 0 },
            cause = 'coroutineComplete',
        })
    if result ~= 'applied' then
        return
    end

    bahamut.quest.refreshENpcs(player:getQuest(quest.questId))
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, goldCourtEntry.x, goldCourtEntry.y, goldCourtEntry.z, goldCourtEntry.rot, bahamut.zone.ULDAH_209)
end

local function prisonerOnTrigger(player, activeQuest, eventName, talkedFlag)
    quest:delegate(player, activeQuest, eventName)
    player:endEvent()
    activeQuest = player:getQuest(quest.questId)
    if activeQuest == nil then
        return
    end

    quest:setFlag(activeQuest, talkedFlag, true)
    activeQuest:updateENpcs()
end

-- The companion repeats its line any time; retail players talked to it before
-- and after the prisoners, and the exit opens once all three are heard.
local function cellCompanionOnTrigger(player, npc, activeQuest)
    quest:delegateCompanion(player, activeQuest, 'pE20')
    player:endEvent()
    activeQuest = player:getQuest(quest.questId)
    if activeQuest == nil then
        return
    end

    if quest:getFlag(activeQuest, 'CloudyTalked') and quest:getFlag(activeQuest, 'EmotionlessTalked') then
        quest:setFlag(activeQuest, 'CompanionBriefed', true)
    end

    activeQuest:updateENpcs()
end

-- The first talk at Prog 25 opens Parley with that captive; only the first unlock
-- of a run also names the interaction menu (EaqSFHsk1gE 00:00:12, FKfZzY_V99o 00:00:50).
local function temperedCaptiveOnTrigger(player, npc, activeQuest)
    local captive = temperedCaptives[npc:getActorClassId()]
    if captive ~= nil and quest:getProg(player) == 25 and not quest:getFlag(activeQuest, 'CaptivesStopped') and
        not quest:getFlag(activeQuest, captive.settledFlag) then
        if not quest:getFlag(activeQuest, captive.introducedFlag) then
            -- 51034 "You may now parley with [$E8(2)] as part of [$E8(1)]."
            player:sendGameMessage(getWorldMaster(), 51034, bahamut.messageType.SYSTEM,
                bahamut.quest.mainScenario.LORD_ERRANT, captive.displayNameId)
            if not quest:getFlag(activeQuest, 'ParleyUnlockShown') then
                player:sendGameMessage(getWorldMaster(), parleyTargetMessageId, bahamut.messageType.SYSTEM, 0, captive.displayNameId)
                quest:setFlag(activeQuest, 'ParleyUnlockShown', true)
            end

            quest:setFlag(activeQuest, captive.introducedFlag, true)
        else
            player:sendGameMessage(getWorldMaster(), parleyTargetMessageId, bahamut.messageType.SYSTEM, 0, captive.displayNameId)
        end
    elseif captive ~= nil then
        player:sendGameMessage(player, getWorldMaster(), bahamut.parley.message.UNABLE_TO_PARLEY,
            bahamut.messageType.SYSTEM, 0, 0, npc)
    end

    player:endEvent()
end

-- The class topic is 1000 plus the class id (xtx/negotiationItem rows 1002-1041).
-- A class without a row adds nothing.
local function getCaptiveTopics(player)
    local topics = {}
    for index, topic in ipairs(captiveTopics) do
        topics[index] = topic
    end

    local classTopic = 1000 + player:getClass()
    if bahamut.parley.topicIcon[classTopic] ~= nil then
        topics[#topics + 1] = classTopic
    end

    return topics
end

for _, captive in pairs(temperedCaptives) do
    bahamut.parley.register(captive.uniqueId,
        {
            tribe = 'tempered',
            negotiationRow = captive.negotiationRow,
            displayNameId = captive.displayNameId,
            topics = captiveTopics,
            topicsFor = getCaptiveTopics,
            canParley = function(player)
                if not player:hasQuest(bahamut.quest.mainScenario.LORD_ERRANT) or quest:getProg(player) ~= 25 then
                    return false
                end

                local area = player:getPrivateArea()
                return area ~= nil and area.name == quest.contentAreas.bowl.content and
                    not quest:getFlag(player, 'CaptivesStopped') and
                    quest:getFlag(player, captive.introducedFlag) and
                    not quest:getFlag(player, captive.settledFlag)
            end,
            -- Tutorial rows 40421-40426 play on the first game of this quest's run.
            shouldShowTutorial = function(player)
                return quest:setFlag(player, 'ParleyTutorialSeen', true)
            end,
            -- The tutorial's closing row 40427 plays with the first win of the duty run.
            shouldShowWinTutorial = function(player)
                return quest:setFlag(player, 'ParleyWinSeen', true)
            end,
            onGameStarted = function(player) end,
            -- A win removes the paired hostile with no line (FKfZzY_V99o 00:04:30).
            onGameEnded = function(player, outcome)
                if outcome == 'won' then
                    quest:setFlag(player, captive.settledFlag, true)
                end
            end,
        })
end

-- sqrwa goes before the completion, which clears the handle a queued
-- delegate carries; neither caller runs under a recorded completion.
local function payReward(player, activeQuest)
    -- The linkshell outlives the quest row, so an unread call must end before the completion.
    activeQuest:endOfNpcLsMsgs()
    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    local result = quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = 35, to = 36 },
            journal = { phase = 20 },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        -- Man402's distress call rides the Path pearl before Tataru's offer, so the payout
        -- hands the story on silently.
        quest:completeAndStartSequel(player, bahamut.quest.mainScenario.OF_MEN_THEY_SING, true)
    end
end

quest.afterWarpDirector = 'AfterQuestWarpDirector'

quest.onNotice = function(player, activeQuest, target)
    if quest:getProg(player) == 35 and quest:getFlag(activeQuest, 'RewardSceneSeen') then
        dismissNowLoadingVeil(player, activeQuest)
        -- The veil lift can park the coroutine, so resolve the quest again.
        activeQuest = player:getQuest(bahamut.quest.mainScenario.LORD_ERRANT)
        if activeQuest ~= nil then
            payReward(player, activeQuest)
        end
    end

    player:endEvent()
end

-- A notice lost on the way out leaves the scene seen and the reward unpaid, so
-- Tataru pays it on the next talk, the engine-hook route and this never both holding.
local function tataruFallbackOnTrigger(player, npc, activeQuest)
    payReward(player, activeQuest)
    player:endEvent()
end

quest.sections =
{
    -- The Gold Court: the companion spawned by the content script.
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Path_Companion'] =
            {
                onTrigger = goldCourtCompanionOnTrigger,
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
            },
        },
    },

    -- The cell: both prisoners and the companion spawned by the content script.
    {
        check = function(player, prog)
            return prog == 15
        end,

        [bahamut.zone.SOUTHERN_THANALAN] =
        {
            ['Man308_Cloudy_Eyed_Prisoner'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    prisonerOnTrigger(player, activeQuest, 'processEvent020_1', 'CloudyTalked')
                end,
            },
            ['Man308_Emotionless_Prisoner'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    prisonerOnTrigger(player, activeQuest, 'processEvent020_2', 'EmotionlessTalked')
                end,
            },
            ['Path_Companion'] = { onTrigger = cellCompanionOnTrigger },
        },
    },

    -- The Bowl: the three named captives are Parley opponents until the captive
    -- phase ends. No Man308 pack exists for the companion there.
    {
        check = function(player, prog)
            return prog == 25
        end,

        [bahamut.zone.THE_BOWL_OF_EMBERS] =
        {
            ['Man308_Tempered_Lalafell_Maid'] = { onTrigger = temperedCaptiveOnTrigger },
            ['Man308_Tempered_Elezen'] = { onTrigger = temperedCaptiveOnTrigger },
            ['Man308_Tempered_Midlander'] = { onTrigger = temperedCaptiveOnTrigger },
            ['Path_Companion'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    player:endEvent()
                end,
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog, activeQuest)
            return prog == 35 and quest:getFlag(activeQuest, 'RewardSceneSeen')
        end,

        [bahamut.zone.MERCHANTS_WARD] =
        {
            ['Tataru'] = { onTrigger = tataruFallbackOnTrigger },
        },
    },
}

return quest
