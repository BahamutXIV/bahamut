-----------------------------------
-- Quest: Court in the Sands
-- Quest ID: 110010
-- Quest Actor: Man0u1
-- Wiki: https://bahamut.miraheze.org/wiki/Court_in_the_Sands
-- Seq 0:   Quicksand opening, then talk Momodi
-- Seq 5:   Momodi sends to Camp Black Brush
-- Seq 10:  attuned, report to Momodi
-- Seq 12:  take the Coliseum Pass
-- Seq 15:  sell the flower and fight the coliseum match
-- Seq 45:  talk to Linette
-- Seq 50:  F'lhaminn's teaching lesson
-- Seq 57:  calm the Manic and Maddened Miners
-- Seq 58:  the recovered scene
-- Seq 60:  push through the Gate of Nald
-- Seq 65:  the escort duty to camp
-- Seq 70:  report at Ascilia's camp
-- Seq 80:  pay for the Concern stage
-- Seq 85:  linkpearl read advances to the Phrontistery
-- Seq 90:  talk to Nogeloix at the Phrontistery
-- Seq 95:  enter the ward door
-- Seq 100: the ward rounds
-- Seq 105: leave the ward
-- Seq 110: turn in to Momodi
-- Seq 111: the completion journal write
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.COURT_IN_THE_SANDS, 'Quest/QuestDirectorMan0u101')

quest.flags =
{
    MaddenedCalmed = 1, -- SEQ 57: the Maddened Miner answered the beckon
    StagePaid = 2,      -- SEQ 80: the stage cutscene's 3000 gil is one-shot
}

quest.counters =
{
    goldsmith = 0, -- 0 = Eshtaime's pending, 1 = flower sold
    gladiator = 1, -- 0 pending, 1 recruit CS seen, 2 pass checked
    teachStep = 2, -- SEQ 50: teach steps completed (0..6)
    manicStep = 3, -- SEQ 57: Manic Miner sequence progress (0..3)
}

-- 6000 gil + 200 exp per client quest_new_reward.csv row 110010.
quest.rewards =
{
    ['completion:event'] = { exp = 200, gil = 6000 },
}

quest.contentAreas =
{
    coliseum =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man0u101',
        content = 'SimpleContentMan0u101',
        contentZoneId = bahamut.zone.ULDAH_209,
    },

    escort =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man0u102',
        content = 'SimpleContentMan0u102',
        contentZoneId = bahamut.zone.CENTRAL_THANALAN,
        from = 'currentArea',
        director = 'Quest/QuestDirectorMan0u102',
    },
}

-- Each of these answers through a public-zone actor and its Man0u1
-- private-area double, both spawns of the same character, so one hook
-- table serves both names under a single group key.
quest.npcAliases =
{
    Momodi = { 'Momodi', 'Man0u1_Momodi' },
    Elecotte = { 'Elecotte', 'Man0u1_Elecotte' },
    Lulutsu = { 'Lulutsu', 'Man0u1_Lulutsu_Lobby' },
    Linette = { 'Linette', 'Man0u1_Linette_Scene' },
    Flhaminn = { 'Flhaminn_Stage', 'Man0u1_Flhaminn_Teach', 'Man0u1_Flhaminn_Scene' },
    Abylgo_Hamylgo = { 'Abylgo_Hamylgo', 'Man0u1_Abylgo_Hamylgo' },
    Papawa = { 'Papawa', 'Man0u1_Papawa_Lobby' },
    Fruhybolg = { 'Fruhybolg', 'Man0u1_Fruhybolg' },
    Swerdahrm = { 'Swerdahrm', 'Man0u1_Swerdahrm' },
    Gate_Trig = { 'Gate_Trig', 'Man0u1_Gate_Trig' },
}

local textId = bahamut.questText.courtInTheSands

local manicSequence = { 6, 1, 3 }

-- The teaching scene's ambient crowd, shared by the lesson phase and the miner
-- phase; the miners themselves arm separately once the lesson is over.
local teachSceneCrowd =
{
    bahamut.enpcClass.LINETTE,
    bahamut.enpcClass.CORGUEVAIS_SCENE,
    bahamut.enpcClass.NITTMA_GUTTMA,
    bahamut.enpcClass.TYAGO_MOUI,
    bahamut.enpcClass.SHILGEN,
    bahamut.enpcClass.NORTMOEN,
    bahamut.enpcClass.MAUDLIN_MINER,
    bahamut.enpcClass.MOCKING_MINER,
    bahamut.enpcClass.MONITORING_MINER,
    bahamut.enpcClass.DISPLEASED_DANCER,
    bahamut.enpcClass.MUSCULAR_MINER,
    bahamut.enpcClass.CLOSE_FISTED_WOMAN,
    bahamut.enpcClass.ASTONISHED_ADVENTURER,
}

-- The sickroom crowd, ambient at every ward phase.
local wardCrowd =
{
    bahamut.enpcClass.SLOW_WITTED_MINER,
    bahamut.enpcClass.MUSCULAR_MINER,
    bahamut.enpcClass.QUALMISH_MINER,
    bahamut.enpcClass.WORRISOME_ASSISTANT,
    bahamut.enpcClass.WELL_WASHED_LEECH,
}

local function isManicMinerMarked(player, prog, activeQuest)
    return activeQuest:getCounter(quest.counters.manicStep) < #manicSequence
end

local function isMaddenedMinerMarked(player, prog, activeQuest)
    return activeQuest:getCounter(quest.counters.manicStep) >= #manicSequence and
        not quest:getFlag(player, 'MaddenedCalmed')
end

-- A phase's ENpc list in the order the update writes it: a crowd list expands to
-- plain talk-only entries in place, a bare enum value stands for itself, and a
-- written entry stands for itself.
local function expandPhaseEnpcs(items)
    local entries = {}
    for _, item in ipairs(items) do
        if type(item) == 'number' then
            entries[#entries + 1] = item
        elseif item.enpc == nil then
            for _, actorClassId in ipairs(item) do
                entries[#entries + 1] = actorClassId
            end
        else
            entries[#entries + 1] = item
        end
    end

    return entries
end

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            bahamut.enpcClass.OTOPA_POTTOPA,
            bahamut.enpcClass.UNDAUNTED_ADVENTURER,
            bahamut.enpcClass.GREEDY_MERCHANT,
            bahamut.enpcClass.SPRY_SALESMAN,
            bahamut.enpcClass.LIONHEARTED_ADVENTURER,
            bahamut.enpcClass.UPBEAT_ADVENTURER,
            bahamut.enpcClass.SEEMINGLY_CALM_ADVENTURER,
            bahamut.enpcClass.OVERCOMPETITIVE_ADVENTURER,
            bahamut.enpcClass.THANCRED,
            { enpc = bahamut.enpcClass.MOMODI, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.courtInTheSands.MOMODI },
    },

    [5] =
    {
        enpcs = { bahamut.enpcClass.MOMODI },
        markers = { bahamut.journalMarker.courtInTheSands.CAMP_BLACK_BRUSH },
    },

    [10] =
    {
        enpcs = { { enpc = bahamut.enpcClass.MOMODI, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.courtInTheSands.MOMODI },
    },

    [12] =
    {
        enpcs = { { enpc = bahamut.enpcClass.MOMODI, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.courtInTheSands.MOMODI },
    },

    -- The gladiator leg reads the guild counter, so this phase derives in a
    -- function.
    [15] =
    {
        enpcs = function(player, prog, activeQuest)
            local flowerSold = activeQuest:getCounter(quest.counters.goldsmith)
            local gladiatorStep = activeQuest:getCounter(quest.counters.gladiator)

            local icon = bahamut.questIcon
            local enpc = bahamut.enpcClass
            activeQuest:setENpc(enpc.MOMODI, icon.NONE, true, false, false)
            activeQuest:setENpc(enpc.ELECOTTE, flowerSold == 0 and icon.MAP or icon.NONE, true, false, false)
            activeQuest:setENpc(enpc.HNAUFRID, icon.NONE, true, false, false)
            activeQuest:setENpc(enpc.PAMISOLAUX, icon.NONE, true, false, false)
            activeQuest:setENpc(enpc.LULUTSU, gladiatorStep == 1 and icon.MAP or icon.NONE, true, false, false)
            -- Step 3 is the mid-duty state; an abandoned match re-arms the
            -- arena push so it can restart a fresh instance.
            local arenaArmed = gladiatorStep == 0 or gladiatorStep == 2 or gladiatorStep == 3
            activeQuest:setENpc(enpc.ARENA_TRIGGER, arenaArmed and icon.HIDE or icon.NONE, false, false, arenaArmed)
            activeQuest:setENpc(enpc.PAPAWA, icon.NONE, true, false, false)
            activeQuest:setENpc(enpc.ABYLGO_HAMYLGO, icon.NONE, true, false, false)
            activeQuest:setENpc(enpc.FRUHYBOLG, icon.NONE, true, false, false)
            activeQuest:setENpc(enpc.SWERDAHRM, icon.NONE, true, false, false)
            activeQuest:setENpc(enpc.QMHALAWI, icon.NONE, true, false, false)
            activeQuest:setENpc(enpc.UNDEFEATED_GLADIATOR, icon.NONE, true, false, false)
            activeQuest:setENpc(enpc.POORLY_OUTFITTED_GLADIATOR, icon.NONE, true, false, false)
            activeQuest:setENpc(enpc.DISHEARTENED_GLADIATOR, icon.NONE, true, false, false)
            activeQuest:setENpc(enpc.AGGRIEVED_GLADIATOR, icon.NONE, true, false, false)
            -- The post-match scene advances from the stairs proximity push, the
            -- only armed exit from PA 209/6, so it stays armed for all of step 4.
            local stairsArmed = gladiatorStep == 4
            activeQuest:setENpc(enpc.STAIRS_TRIGGER, stairsArmed and icon.HIDE or icon.NONE, false, false, stairsArmed)
        end,

        markers =
        {
            { marker = bahamut.journalMarker.courtInTheSands.ESHTAIME, when = function(player, prog, activeQuest) return activeQuest:getCounter(quest.counters.goldsmith) == 0 end },
            { marker = bahamut.journalMarker.courtInTheSands.COLISEUM, when = function(player, prog, activeQuest) return activeQuest:getCounter(quest.counters.gladiator) < 5 end },
        },
    },

    [45] =
    {
        enpcs =
        {
            bahamut.enpcClass.SHILGEN,
            bahamut.enpcClass.TYAGO_MOUI,
            bahamut.enpcClass.NORTMOEN,
            { enpc = bahamut.enpcClass.LINETTE, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.courtInTheSands.LINETTE },
    },

    [50] =
    {
        enpcs = expandPhaseEnpcs(
            {
                { enpc = bahamut.enpcClass.FLHAMINN_SCENE, icon = bahamut.questIcon.MAP, emote = true },
                teachSceneCrowd,
                bahamut.enpcClass.MANIC_MINER,
                bahamut.enpcClass.MADDENED_MINER,
            }),

        markers = { bahamut.journalMarker.courtInTheSands.FLHAMINN_TEACH },
    },

    [57] =
    {
        enpcs = expandPhaseEnpcs(
            {
                -- Disarm her emote channel once the miner phase starts.
                bahamut.enpcClass.FLHAMINN_SCENE,
                { enpc = bahamut.enpcClass.MANIC_MINER,    icon = bahamut.questIcon.MAP, when = isManicMinerMarked,    emote = isManicMinerMarked },
                -- The Maddened icon waits its turn, but his emote stays enabled so
                -- an early beckon earns the rebuff dialogue instead of silence.
                { enpc = bahamut.enpcClass.MADDENED_MINER, icon = bahamut.questIcon.MAP, when = isMaddenedMinerMarked, emote = function(player) return not quest:getFlag(player, 'MaddenedCalmed') end },
                teachSceneCrowd,
            }),

        markers =
        {
            -- Wiki order: Manic first, the Maddened beckon closes the action.
            { marker = bahamut.journalMarker.courtInTheSands.MANIC_MINER,    when = isManicMinerMarked },
            { marker = bahamut.journalMarker.courtInTheSands.MADDENED_MINER, when = isMaddenedMinerMarked },
        },
    },

    [58] =
    {
        enpcs =
        {
            bahamut.enpcClass.CORGUEVAIS_SCENE,
            bahamut.enpcClass.LINETTE,
            bahamut.enpcClass.TYAGO_MOUI,
            bahamut.enpcClass.DISPLEASED_DANCER,
            bahamut.enpcClass.NITTMA_GUTTMA,
            bahamut.enpcClass.MAUDLIN_MINER,
            bahamut.enpcClass.MONITORING_MINER,
            bahamut.enpcClass.MUSCULAR_MINER,
            -- The PA8 spawn set only carries the 1000842 scene class (not the
            -- plain 1000038 F'lhaminn), so the advancer rides that instead.
            { enpc = bahamut.enpcClass.FLHAMINN_SCENE, icon = bahamut.questIcon.MAP },
        },
    },

    [60] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.GATE_OF_NALD_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.courtInTheSands.GATE_OF_NALD },
    },

    [65] =
    {
        -- Escort in progress: a failed duty ejects the player here holding this
        -- phase, so the gate must stay armed to allow a retry.
        enpcs =
        {
            { enpc = bahamut.enpcClass.GATE_OF_NALD_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.courtInTheSands.CAMP_BLACK_BRUSH },
    },

    [70] =
    {
        enpcs =
        {
            bahamut.enpcClass.CORGUEVAIS_SCENE,
            bahamut.enpcClass.UNTIDY_OUTLANDER,
            bahamut.enpcClass.MALNOURISHED_MIDLANDER,
            bahamut.enpcClass.HELPLESS_HYUR,
            bahamut.enpcClass.FLHAMINN,
            { enpc = bahamut.enpcClass.CAMP_ECHO_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.ASCILIA_CAMP,      icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.courtInTheSands.ASCILIA_CAMP },
    },

    [80] =
    {
        enpcs =
        {
            bahamut.enpcClass.MOMODI,
            -- Payment fires from a proximity stage push instead of a world-spawn
            -- talk; armed unconditionally so a disconnect mid-cutscene can re-push.
            { enpc = bahamut.enpcClass.STAGE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.courtInTheSands.CONCERN_STAGE },
    },

    -- Pearl-pending: the SEQ 80 push already granted the Concern pearl and the
    -- npcLS read advances to SEQ 90, so nothing arms here.
    [85] = {},

    [90] =
    {
        enpcs =
        {
            bahamut.enpcClass.KYLENE,
            { enpc = bahamut.enpcClass.NOGELOIX, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.courtInTheSands.PHRONTISTERY },
    },

    [95] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.WARD_DOOR, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.courtInTheSands.WARD_DOOR },
    },

    [100] =
    {
        enpcs = expandPhaseEnpcs(
            {
                wardCrowd,
                { enpc = bahamut.enpcClass.WARD_ROUNDS_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
                -- Rescue for a character outside zone 180 (warp failure, teleport
                -- out): the talk rolls back to SEQ 95 so the ward door re-arms.
                { enpc = bahamut.enpcClass.NOGELOIX,            icon = bahamut.questIcon.MAP },
            }),

        -- The rescue pointer back to the guild; harmless while inside the ward.
        markers = { bahamut.journalMarker.courtInTheSands.PHRONTISTERY },
    },

    [105] =
    {
        enpcs = expandPhaseEnpcs(
            {
                wardCrowd,
                -- icon.NONE: the trigger is a pure exit here, not an objective.
                { enpc = bahamut.enpcClass.WARD_EXIT_TRIGGER, talk = false, push = true },
                -- Keep the city rescue pointer only while the pearl is unlit.
                {
                    enpc = bahamut.enpcClass.MOMODI,
                    icon = bahamut.questIcon.MAP,
                    when = function(player, prog, activeQuest)
                        return activeQuest:getNpcLsFrom() == 0
                    end,
                },
            }),
    },

    [110] =
    {
        enpcs = expandPhaseEnpcs(
            {
                { enpc = bahamut.enpcClass.MOMODI,            icon = bahamut.questIcon.PLATE },
                { enpc = bahamut.enpcClass.WARD_EXIT_TRIGGER, talk = false,                  push = true },
                wardCrowd,
            }),

        markers = { bahamut.journalMarker.courtInTheSands.MOMODI },
    },
}

-- SEQ 5/10/12's pack has no phase advance on read (pending-call flavor text)
-- the other three packs advance the quest one step past their trailing phase.
local npcLsMsgAttune = { textId.CAMP_BLACK_BRUSH_DIRECTIONS }
local npcLsMsgGsmGld = { textId.MINERAL_CONCERN_HIRING, textId.MINE_FREELOADERS, textId.WALL_POOR_HELP_NEEDED }
local npcLsMsgConcern = { textId.AMAJINA_TASTE_OF_WORK, textId.CAVEIN_REPORT, textId.PHRONTISTERY_WORK_HINT }
local npcLsMsgComplete = { textId.MINERS_MOSTLY_SAFE, textId.QUICKSAND_KEEPSAKE }

-- SEQ 15/85/105 advance one phase past the pack they open; the linkshell
-- milestones carry no reward, matching Limsa's pearl-read shape.
quest.npcLsFlow =
{
    sender = bahamut.displayName.MOMODI,
    packs =
    {
        [5] = npcLsMsgAttune,
        [10] = npcLsMsgAttune,
        [12] = npcLsMsgAttune,
        [15] = npcLsMsgGsmGld,
        [45] = npcLsMsgGsmGld,
        [85] = npcLsMsgConcern,
        [90] = npcLsMsgConcern,
        [105] = npcLsMsgComplete,
        [110] = npcLsMsgComplete,
    },
    advances =
    {
        [15] = { to = 45, milestone = 'linkshell:045' },
        [85] = { to = 90, milestone = 'linkshell:090' },
        [105] = { to = 110, milestone = 'linkshell:110' },
    },
    onFirstRead = function(player, activeQuest, phase)
        if phase ~= 5 then
            return
        end

        bahamut.widgets.showTutorialSuccess(player, bahamut.uiText.NPC_LINKPEARL_SUCCESS)
        bahamut.widgets.closeTutorial(player)
        bahamut.widgets.endTutorial(player)
    end,
}

quest.getJournalInformation = function(player, activeQuest)
    local phase = activeQuest:getPhase()
    local velodyna = 0
    local pass = 0
    if phase <= 15 and activeQuest:getCounter(quest.counters.goldsmith) == 0 then
        velodyna = bahamut.item.VELODYNA_COSMOS
    end

    if phase >= 12 and phase <= 15 and activeQuest:getCounter(quest.counters.gladiator) < 4 then
        pass = bahamut.item.COLISEUM_PASS
    end

    return 0, velodyna, pass
end

quest.onNotice = function(player, activeQuest, target)
    if activeQuest:getPhase() == 0 then
        player:runEventFunction('delegateEvent', player, activeQuest, 'processEvent000_1')
    elseif activeQuest:getPhase() == 5 then
        dismissNowLoadingVeil(player, activeQuest)
        callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventTu_001')
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

quest.afterWarpDirector = 'AfterQuestWarpDirector'

-- The pending camp step also accepts a retouch after normal attunement.
quest.onAetheryteAttune = function(player, activeQuest, aetheryte)
    if quest:getProg(player) ~= 5 or
        player:getZoneId() ~= bahamut.zone.CENTRAL_THANALAN or
        aetheryte:getActorClassId() ~= bahamut.aetheryte.CAMP_BLACK_BRUSH then
        return nil
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent013')
    -- Consume an unread pending call so the pearl drops to possessed-idle
    -- instead of leaving a stale glow on this client-delivered action.
    if activeQuest:getNpcLsFrom() ~= 0 then
        activeQuest:endOfNpcLsMsgs()
    end

    return
    {
        milestone = 'camp:attuned',
        prog = { from = 5, to = 10 },
        journal = { phase = 10 },
        cause = 'coroutineComplete',
    }
end

-- Shared by both content directors; every re-read guards against a quest
-- that died across a yield.
quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.COURT_IN_THE_SANDS)
    if activeQuest == nil then
        return
    end

    local phase = activeQuest:getPhase()

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'questBaseRewardSeting')
    player:endEvent()

    if phase == 15 then
        waitForSignal('coliseumFought')

        -- Only a resume inside the coliseum duty advances this parked waiter.
        activeQuest = player:getQuest(bahamut.quest.mainScenario.COURT_IN_THE_SANDS)
        if activeQuest == nil or activeQuest:getPhase() ~= 15 then
            return
        end

        wait(2)
        activeQuest = player:getQuest(bahamut.quest.mainScenario.COURT_IN_THE_SANDS)
        if activeQuest == nil or activeQuest:getPhase() ~= 15 then
            return
        end

        kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
        activeQuest = player:getQuest(bahamut.quest.mainScenario.COURT_IN_THE_SANDS)
        if activeQuest == nil or activeQuest:getPhase() ~= 15 then
            return
        end

        callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent035')
        activeQuest = player:getQuest(bahamut.quest.mainScenario.COURT_IN_THE_SANDS)
        if activeQuest == nil or activeQuest:getPhase() ~= 15 then
            return
        end

        -- The waiter supplies the completion cause.
        local result = quest:transition(player,
            {
                milestone = 'coliseum:complete',
                prog = { from = 15, to = 15 },
                journal =
                {
                    phase = 15,
                    counters =
                    {
                        [quest.counters.gladiator] = 4,
                    },
                },
                cause = 'coroutineComplete',
            })
        if result ~= 'applied' then
            return
        end

        activeQuest:updateENpcs()
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
        player:endEvent()
        player:getZone():contentFinished()
        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 6, 15, -177.767, 189.973, 216.744, 3.118, bahamut.zone.ULDAH_209)
    elseif phase == 65 then
        waitForSignal('man0u1EscortComplete')

        -- The snapshot is frozen at hook entry, so resuming at all means
        -- success: the content script's fail path never signals.
        activeQuest = player:getQuest(bahamut.quest.mainScenario.COURT_IN_THE_SANDS)
        if activeQuest == nil or activeQuest:getPhase() ~= 65 then
            return
        end

        -- Reaching the camp ends the duty and plays the arrival scene in
        -- one action, matching retail's camp trigger.
        wait(2)
        activeQuest = player:getQuest(bahamut.quest.mainScenario.COURT_IN_THE_SANDS)
        if activeQuest == nil or activeQuest:getPhase() ~= 65 then
            return
        end

        kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
        activeQuest = player:getQuest(bahamut.quest.mainScenario.COURT_IN_THE_SANDS)
        if activeQuest == nil or activeQuest:getPhase() ~= 65 then
            return
        end

        callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent080')
        activeQuest = player:getQuest(bahamut.quest.mainScenario.COURT_IN_THE_SANDS)
        if activeQuest == nil or activeQuest:getPhase() ~= 65 then
            return
        end

        local result = quest:transition(player,
            {
                milestone = 'escort:complete',
                prog = { from = 65, to = 70 },
                journal = { phase = 70 },
                cause = 'coroutineComplete',
            })
        if result ~= 'applied' then
            return
        end

        activeQuest:updateENpcs()
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
        player:endEvent()
        player:getZone():contentFinished()
        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 4, 15, 51.855, 200.027, -482.399, -2.953, bahamut.zone.CENTRAL_THANALAN)
    end
end

local function reloadZoneInPlace(player, zoneId)
    player:endEvent()
    local pos = player:getPos()
    getWorldManager():changeZone(player, nil, 0, 15, pos[0], pos[1], pos[2], pos[3], zoneId)
end

-- Retail's teaching order with the emote and motion message each step answers
-- the client names its own step, so dispatch keys on the event name.
local emoteSteps =
{
    { eventName = 'emoteDefault1', doEmoteId = 3,  motionMsg = 21021 }, -- Furious (103)
    { eventName = 'emoteDefault2', doEmoteId = 8,  motionMsg = 21071 }, -- Beckon  (108)
    { eventName = 'emoteDefault3', doEmoteId = 21, motionMsg = 21201 }, -- Laugh   (121)
    { eventName = 'emoteDefault4', doEmoteId = 25, motionMsg = 21241 }, -- Deny    (125)
    { eventName = 'emoteDefault5', doEmoteId = 40, motionMsg = 21391 }, -- Upset   (140)
    { eventName = 'emoteDefault6', doEmoteId = 35, motionMsg = 21341 }, -- Soothe  (135)
}

local function getEmoteStepIndex(eventName)
    for index, step in ipairs(emoteSteps) do
        if step.eventName == eventName then
            return index
        end
    end

    return 1
end

-- Momodi's SEQ 45 call opens once both SEQ 15 legs are terminal, in either
-- order.
local function grantSeq15Pearl(activeQuest, goldsmithStep, gladiatorStep)
    if goldsmithStep >= 1 and gladiatorStep >= 5 and
        activeQuest.newNpcLsMsg and activeQuest:getNpcLsFrom() == 0 then
        activeQuest:newNpcLsMsg(1)
    end
end

-- The gladiator leg's two proximity pushes: the action advances on the counter
-- pair the push carries, then ejects to the destination that push owns.
local function newGladiatorPush(eventName, milestone, counters, warp)
    return
    {
        onPush = quest:progressEvent(eventName),
        onFinish = function(player, npc, activeQuest)
            if quest:advanceHandler(quest:advance(milestone, 15, counters))(player, npc, activeQuest) ~= 'applied' then
                return
            end

            grantSeq15Pearl(activeQuest,
                activeQuest:getCounter(quest.counters.goldsmith),
                counters[quest.counters.gladiator] or activeQuest:getCounter(quest.counters.gladiator))
            player:endEvent()
            getWorldManager():changeZone(player, unpack(warp, 1, 8))
        end,
    }
end

-- One shared teaching-scene crowd: each class answers its own line, and a class
-- the scene does not map falls back to F'lhaminn's closing line.
local teachSceneLines =
{
    [bahamut.enpcClass.FLHAMINN_SCENE] = 'processEvent051_1',
    [bahamut.enpcClass.LINETTE] = 'processEvent050_2',
    [bahamut.enpcClass.MAUDLIN_MINER] = 'processEvent050_3',
    [bahamut.enpcClass.MOCKING_MINER] = 'processEvent050_4',
    [bahamut.enpcClass.MONITORING_MINER] = 'processEvent050_5',
    [bahamut.enpcClass.DISPLEASED_DANCER] = 'processEvent050_6',
    [bahamut.enpcClass.MUSCULAR_MINER] = 'processEvent050_7',
    [bahamut.enpcClass.CLOSE_FISTED_WOMAN] = 'processEvent050_8',
    [bahamut.enpcClass.ASTONISHED_ADVENTURER] = 'processEvent050_9',
    [bahamut.enpcClass.NITTMA_GUTTMA] = 'processEvent050_10',
    [bahamut.enpcClass.CORGUEVAIS_SCENE] = 'processEvent050_11',
    [bahamut.enpcClass.TYAGO_MOUI] = 'processEvent050_12',
    [bahamut.enpcClass.MANIC_MINER] = 'processEvent050_13',
    [bahamut.enpcClass.MADDENED_MINER] = 'processEvent050_14',
}

-- The lesson answers the step the client performed: the expected step moves the
-- teach counter on, and anything else earns the correction line.
local function teachSceneOnEmote(player, npc, activeQuest, eventName)
    local index = getEmoteStepIndex(eventName)
    local step = activeQuest:getCounter(quest.counters.teachStep)
    local answer = 'processEvent051_7'
    if step < #emoteSteps and index == step + 1 then
        answer = step + 1 < #emoteSteps
            and 'processEvent051_' .. (step + 2) or 'processEvent051_8'
    end

    return quest:progressEvent(answer)
end

local function teachSceneOnFinish(player, npc, activeQuest, eventName)
    local step = activeQuest:getCounter(quest.counters.teachStep)
    if not string.find(eventName or '', 'processEvent051_') or step >= #emoteSteps then
        return
    end

    local answered = tonumber(string.match(eventName, '(%d+)$')) or 0
    if answered ~= step + 2 and not (step == 5 and answered == 8) then
        return
    end

    local nextPhase = step + 1 < #emoteSteps and 50 or 57
    quest:advanceHandler(quest:advance('teach:step' .. tostring(answered), nextPhase,
        { [quest.counters.teachStep] = step + 1 }))(player, npc, activeQuest)
end

local maddenedStep = 2
-- Every emote (1..6) at either miner answers with a mapped dialogue event,
-- correct or not.
local manicEmoteEvents = { 'processEvent055_1', 'processEvent055_3', 'processEvent055_2', 'processEvent055_3', 'processEvent055_1', 'processEvent055_3' }
local maddenedEmoteEvents = { 'processEvent056_1', 'processEvent056_2', 'processEvent056_3', 'processEvent056_2', 'processEvent056_1', 'processEvent056_3' }

local lessonRoute =
{
    onTrigger = function(player, npc)
        return quest:progressEvent(
            teachSceneLines[npc:getActorClassId()] or 'processEvent051_8')
    end,
    onEmote = teachSceneOnEmote,
    onFinish = teachSceneOnFinish,
}

-- Each bystander keeps its own scene line once the miner beat starts.
local sceneLineRoute =
{
    onTrigger = lessonRoute.onTrigger,
}

local function routeEach(names, route)
    local built = {}
    for _, name in ipairs(names) do
        built[name] = route
    end

    return built
end

local lessonEmoteRoute =
{
    onEmote = teachSceneOnEmote,
    onFinish = teachSceneOnFinish,
}

local minerRoute =
{
    onTrigger = function(player, npc)
        local event = npc:getActorClassId() == bahamut.enpcClass.MADDENED_MINER
            and 'processEvent050_14' or 'processEvent050_13'
        return quest:progressEvent(event)
    end,

    onEmote = function(player, npc, activeQuest, eventName)
        local index = getEmoteStepIndex(eventName)
        local event = npc:getActorClassId() == bahamut.enpcClass.MADDENED_MINER
            and maddenedEmoteEvents[index] or manicEmoteEvents[index]
        return quest:progressEvent(event or 'processEvent050_13')
    end,

    -- Each emote is its own event; only the closing one writes the counter and
    -- flag pair and advances to the recovered scene.
    onFinish = function(player, npc, activeQuest, eventName)
        local classId = npc:getActorClassId()
        local manic = activeQuest:getCounter(quest.counters.manicStep)
        local counters = { [quest.counters.manicStep] = manic }
        local maddenedAnswered = false
        local expectedManic = manic < #manicSequence
            and manicEmoteEvents[manicSequence[manic + 1]] or nil
        local expectedMaddened = maddenedEmoteEvents[maddenedStep]
        if classId == bahamut.enpcClass.MANIC_MINER and
            manic < #manicSequence and eventName == expectedManic then
            counters[quest.counters.manicStep] = manic + 1
        elseif classId == bahamut.enpcClass.MADDENED_MINER and
            manic >= #manicSequence and eventName == expectedMaddened then
            maddenedAnswered = true
        end

        if counters[quest.counters.manicStep] >= #manicSequence and maddenedAnswered then
            -- Prog only advances from a completed slice, so calm:complete
            -- records after processEvent060's park resumes.
            callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent060')
            if quest:advanceHandler(quest:advance('calm:complete', 58, counters))(
                    player, npc, activeQuest) == 'applied' then
                -- journal.flags takes the whole flag word; the named write is the
                -- declared surface and the completion hook persists it.
                activeQuest:setFlag('MaddenedCalmed', true)
                player:endEvent()
                getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 8, 15, -106.690, 194.200, 322.540, -0.275, bahamut.zone.ULDAH_209)
            end
        elseif counters[quest.counters.manicStep] ~= manic then
            quest:advanceHandler(quest:advance(
                'calm:step' .. tostring(manicSequence[manic + 1]), 57, counters))(player, npc, activeQuest)
        end
    end,
}

local concernStageRoute =
{
    onPush = quest:progressEvent('processEvent205'),
    onFinish = function(player, npc, activeQuest)
        local alreadyPaid = activeQuest:getFlag('StagePaid')
        if quest:advanceHandler(quest:advance('concern:payment', 85))(
                player, npc, activeQuest) == 'applied' then
            -- journal.flags takes the whole flag word; the named write is the
            -- declared surface and the completion hook persists it.
            activeQuest:setFlag('StagePaid', true)
            if activeQuest.newNpcLsMsg and activeQuest:getNpcLsFrom() == 0 then
                activeQuest:newNpcLsMsg(1)
            end

            reloadZoneInPlace(player, bahamut.zone.ULDAH_209)

            -- One-shot on the stage flag rather than the milestone: a disconnect
            -- mid-cutscene replays the scene without re-paying.
            if not alreadyPaid then
                bahamut.questReward.grant(player, { gil = 3000 })
            end
        end
    end,
}

local wardDoor =
{
    ['Ward_Door'] =
    {
        onPush = quest:progressEvent('processEvent220'),
        onFinish =
        {
            ['processEvent220'] = function(player, npc, activeQuest)
                if quest:advanceHandler(quest:advance('ward:entry', 100))(
                        player, npc, activeQuest) == 'applied' then
                    player:endEvent()
                    getWorldManager():changeZone(player, nil, 0, 15, -204.944, 0.000, -159.944, 1.591, bahamut.zone.MARKET_WARDS_180)
                end
            end,
        },
    },
}

local wardRounds =
{
    ['Man0u1_Seq100_Trig'] =
    {
        onPush = quest:progressEvent('processEvent230'),
        onFinish =
        {
            ['processEvent230'] = function(player, npc, activeQuest)
                if quest:advanceHandler(quest:advance('ward:rounds', 105))(
                        player, npc, activeQuest) == 'applied' then
                    if activeQuest.newNpcLsMsg and activeQuest:getNpcLsFrom() == 0 then
                        activeQuest:newNpcLsMsg(1)
                    end
                end
            end,
        },
    },
}

-- Rescue for a character whose zone-180 warp failed or who was teleported out:
-- Nogeloix replays his reception and rolls the phase back so the door re-arms.
local wardRescue =
{
    ['Nogeloix'] = quest:progressEvent('processEvent210'),

    onFinish =
    {
        ['processEvent210'] = function(player, npc, activeQuest)
            quest:advanceHandler(quest:advance('ward:rescue', 95))(player, npc, activeQuest)
        end,
    },
}

-- These zone 209 doubles stay inert under the ward key.
local sickroomCrowd =
{
    ['Man0u1_Worrisome_Assistant'] = quest:progressEvent('processEvent210_3'),
    ['Man0u1_Wellwashed_Leech'] = quest:progressEvent('processEvent210_5'),
    ['Man0u1_Qualmish_Miner'] = quest:progressEvent('processEvent210_6'),
    ['Man0u1_Muscular_Miner'] = quest:progressEvent('processEvent210_7'),
    ['Man0u1_Muscular_Miner_Ward'] = quest:progressEvent('processEvent210_7'),
    ['Man0u1_Slowwitted_Miner'] = quest:progressEvent('processEvent210_8'),
    ['Man0u1_Maudlin_Miner'] = quest:progressEvent('processEvent210_8'),
    ['Man0u1_Mocking_Miner'] = quest:progressEvent('processEvent210_8'),
    ['Man0u1_Monitoring_Miner'] = quest:progressEvent('processEvent210_8'),
}

-- A pure exit warp: no action advances here, and nothing is delegated.
local wardExit =
{
    ['Man0u1_Seq105_Trig'] =
    {
        onPush = function(player)
            player:endEvent()
            getWorldManager():changeZone(player, nil, 0, 15, -215.248, 229.500, 297.833, 2.895, bahamut.zone.ULDAH_209)
        end,
    },
}

-- Momodi restores the rounds pearl without taking over her default talk.
local function momodiCallRescue(player, npc, activeQuest)
    if activeQuest.newNpcLsMsg and activeQuest:getNpcLsFrom() == 0 then
        activeQuest:newNpcLsMsg(1)
    end

    return false
end

local arenaRecruitPush = newGladiatorPush('processEvent030', 'gladiator:arena',
    { [quest.counters.gladiator] = 1 },
    { 'PrivateAreaMasterPast', 10, 15, -192.241, 194.500, 195.317, -0.008, bahamut.zone.ULDAH_209 })

local arenaDutyJoin =
{
    onPush = quest:progressEvent('contentsJoinAskInBasaClass'),
    -- The client's answer to the duty confirm arrives as the completion's
    -- trailing result; a decline just closes the event.
    onFinish = function(player, npc, activeQuest, eventName, cause, result)
        if result ~= 1 then
            player:endEvent()
            return
        end

        activeQuest:setCounter(quest.counters.gladiator, 3) -- fight handed off; idempotent on re-entry

        local contentArea = quest:createContentArea(player, 'coliseum')
        if contentArea == nil then
            return
        end

        local director = contentArea:getContentDirector()
        player:addDirector(director)
        director:startDirector(false)
        player:setLoginDirector(director)

        player:endEvent()

        -- Kick must ride the warp flush. Earlier delivery corrupts the notice record.
        player:kickEvent(director, 'noticeEvent', true)

        getWorldManager():changeZoneContent(player, contentArea, -199.878, 175.024, 160.217, 1.549, 16)
    end,
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Momodi'] = quest:progressEvent('processEvent010'),

            -- The private-area double keeps a fixed quest-graphic bubble; the public
            -- pair reads their icon from the phase-0 ENpc entry instead.
            ['Momodi_MasterPast_4'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = function(player, npc, activeQuest)
                    if quest:advanceHandler(quest:advance('opening:momodi', 5))(
                            player, npc, activeQuest) ~= 'applied' then
                        return
                    end

                    -- The PA zone script also grants the pearl; the guard keeps both paths idempotent.
                    if activeQuest.newNpcLsMsg and activeQuest:getNpcLsFrom() == 0 then
                        activeQuest:newNpcLsMsg(1)
                    end

                    player:endEvent()
                    quest:kickNoticeDirector(player)
                    reloadZoneInPlace(player, bahamut.zone.ULDAH)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Man0u1_Qs_Undaunted_Adventurer'] = quest:progressEvent('processEvent000_2'),
            ['Man0u1_Qs_Greedy_Merchant'] = quest:progressEvent('processEvent000_3'),
            ['Man0u1_Qs_Spry_Salesman'] = quest:progressEvent('processEvent000_4'),
            ['Man0u1_Qs_Lionhearted_Adv'] = quest:progressEvent('processEvent000_5'),
            ['Man0u1_Qs_Upbeat_Adventurer'] = quest:progressEvent('processEvent000_6'),
            ['Man0u1_Qs_Seemingly_Calm_Adv'] = quest:progressEvent('processEvent000_7'),
            ['Man0u1_Qs_Overcompetitive_Adv'] = quest:progressEvent('processEvent000_8'),
            ['Man0u1_Qs_Otopa_Pottopa'] = quest:progressEvent('processEvent000_9'),
            ['Man0u1_Qs_Thancred'] = quest:progressEvent('processEvent000_10'),
            -- The two Quicksand attendants are scenery at this action.
            ['Man0u1_Popokkuli'] = quest:noAction(),
            ['Man0u1_Seserukka'] = quest:noAction(),
        },
    },

    -- Otopa Pottopa is also the starter for Ring of Deceit; both routes stay
    -- at the default tier since prerequisites keep the journal states exclusive.
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH] = { ['Otopa_Pottopa'] = quest:progressEvent('processEvent000_9') },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.ULDAH] = { ['Momodi'] = quest:progressEvent('processEvent010_2') },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Momodi'] = quest:progressEvent('processEvent015'),

            onFinish =
            {
                ['processEvent015'] = function(player, npc, activeQuest)
                    quest:advanceHandler(quest:advance('opening:attune', 12))(player, npc, activeQuest)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 12
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Momodi'] = quest:progressEvent('processEvent017'),

            onFinish =
            {
                ['processEvent017'] = function(player, npc, activeQuest)
                    if quest:advanceHandler(quest:advance('opening:pass', 15))(
                            player, npc, activeQuest) == 'applied' then
                        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_KEY_ITEM, bahamut.messageType.SYSTEM, bahamut.item.COLISEUM_PASS)
                    end
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 15
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Abylgo_Hamylgo'] = quest:progressEvent('processEvent030_3'),
            ['Papawa'] = quest:progressEvent('processEvent030_4'),
            ['Fruhybolg'] = quest:progressEvent('processEvent030_5'),
            ['Swerdahrm'] = quest:progressEvent('processEvent030_6'),
            ['Man0u1_Qmhalawi'] = quest:progressEvent('processEvent030_7'),
            ['Man0u1_Aggrieved_Gladiator'] = quest:progressEvent('processEvent030_8'),
            ['Man0u1_Undefeated_Gladiator'] = quest:progressEvent('processEvent030_9'),
            ['Man0u1_Poorly_Outfitted_Glad'] = quest:progressEvent('processEvent030_10'),
            ['Man0u1_Disheartened_Gladiator'] = quest:progressEvent('processEvent030_11'),
        },
    },

    {
        check = function(player, prog)
            return prog == 15
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Elecotte'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    if activeQuest:getCounter(quest.counters.goldsmith) == 0 then
                        return quest:progressEvent('processEvent020')
                    end

                    return quest:progressEvent('processEvent020_2')
                end,
            },

            onFinish =
            {
                ['processEvent020'] = function(player, npc, activeQuest)
                    if activeQuest:getCounter(quest.counters.goldsmith) ~= 0 then
                        return
                    end

                    local gladiatorStep = activeQuest:getCounter(quest.counters.gladiator)
                    local result = quest:advanceHandler(quest:advance('gladiator:flower', 15))(
                        player, npc, activeQuest)
                    if result ~= 'applied' and result ~= 'alreadyApplied' then
                        return
                    end

                    -- The sale's counter is the beat's own state, not the milestone's:
                    -- writing it outside the transition lets a re-talk heal a counter
                    -- a wipe removed while the milestone stood.
                    activeQuest:setCounter(quest.counters.goldsmith, 1)
                    if result == 'applied' then
                        bahamut.questReward.grant(player, { gil = 2000 })
                    end

                    grantSeq15Pearl(activeQuest, 1, gladiatorStep)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 15
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Lulutsu'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    if activeQuest:getCounter(quest.counters.gladiator) == 1 then
                        return quest:progressEvent('processEvent030_2')
                    end

                    return quest:progressEvent('processEvent1000_1')
                end,
            },

            onFinish =
            {
                ['processEvent030_2'] = function(player, npc, activeQuest)
                    if activeQuest:getCounter(quest.counters.gladiator) ~= 1 then
                        return
                    end

                    quest:advanceHandler(quest:advance('gladiator:lulutsu', 15,
                        {
                            [quest.counters.gladiator] = 2,
                        }))(player, npc, activeQuest)
                end,
            },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 15 and activeQuest:getCounter(quest.counters.gladiator) == 0
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Man0u1_Arena_Gate_Trig'] = arenaRecruitPush,
            ['Man0u1_Coliseum_Entry_Trig'] = arenaRecruitPush,
        },
    },

    {
        check = function(player, prog, activeQuest)
            -- Step 3 is the mid-duty state; an abandoned match re-enters here.
            local step = activeQuest:getCounter(quest.counters.gladiator)
            return prog == 15 and (step == 2 or step == 3)
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Man0u1_Arena_Gate_Trig'] = arenaDutyJoin,
            ['Man0u1_Coliseum_Entry_Trig'] = arenaDutyJoin,
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 15 and activeQuest:getCounter(quest.counters.gladiator) == 4
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Man0u1_Stairs_Trig'] = newGladiatorPush('processEvent040', 'gladiator:stairs',
                { [quest.counters.gladiator] = 5 },
                { nil, 0, 15, -192.279, 194.500, 203.949, 2.947, bahamut.zone.ULDAH_209 }),
        },
    },

    {
        check = function(player, prog)
            return prog == 45
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Linette'] = quest:progressEvent('processEvent050'),

            onFinish =
            {
                ['processEvent050'] = function(player, npc, activeQuest)
                    if quest:advanceHandler(quest:advance('teach:start', 50))(
                            player, npc, activeQuest) == 'applied' then
                        player:endEvent()
                        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 5, 15, -94.850, 195.500, 316.685, 2.965, bahamut.zone.ULDAH_209)
                    end
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 50
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Flhaminn'] = lessonRoute,
            ['Man0u1_Maudlin_Miner'] = lessonRoute,
            ['Man0u1_Mocking_Miner'] = lessonRoute,
            ['Man0u1_Monitoring_Miner'] = lessonRoute,
            ['Man0u1_Muscular_Miner'] = lessonRoute,
            ['Man0u1_Muscular_Miner_Ward'] = lessonRoute,
            ['Man0u1_Slowwitted_Miner'] = lessonRoute,
            ['Man0u1_Qualmish_Miner'] = lessonRoute,
            ['Man0u1_Wellwashed_Leech'] = lessonRoute,
            ['Man0u1_Worrisome_Assistant'] = lessonRoute,
            ['Man0u1_Corguevais_Scene'] = lessonRoute,
            ['Man0u1_Nittma_Guttma'] = lessonRoute,
            ['Man0u1_Tyago_Moui'] = lessonRoute,
            ['Man0u1_Shilgen'] = lessonRoute,
            ['Man0u1_Nortmoen'] = lessonRoute,
            ['Man0u1_Displeased_Dancer'] = lessonRoute,
            ['Man0u1_Closefisted_Woman'] = lessonRoute,
            ['Man0u1_Astonished_Adv'] = lessonRoute,
        },
    },

    {
        check = function(player, prog)
            return prog == 50
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Man0u1_Flhaminn_Teach'] = lessonEmoteRoute,
            ['Man0u1_Manic_Miner'] = lessonEmoteRoute,
            ['Man0u1_Maddened_Miner'] = lessonEmoteRoute,
        },
    },

    {
        check = function(player, prog)
            return prog == 57
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Man0u1_Manic_Miner'] = minerRoute,
            ['Man0u1_Maddened_Miner'] = minerRoute,
        },
    },

    {
        check = function(player, prog)
            return prog == 57
        end,

        [bahamut.zone.ULDAH] = routeEach(
            {
                'Man0u1_Flhaminn_Teach',
                'Man0u1_Flhaminn_Scene',
                'Man0u1_Corguevais_Scene',
                'Man0u1_Nittma_Guttma',
                'Man0u1_Tyago_Moui',
                'Man0u1_Shilgen',
                'Man0u1_Nortmoen',
                'Man0u1_Maudlin_Miner',
                'Man0u1_Mocking_Miner',
                'Man0u1_Monitoring_Miner',
                'Man0u1_Displeased_Dancer',
                'Man0u1_Muscular_Miner',
            }, sceneLineRoute),
    },

    {
        check = function(player, prog)
            return prog == 58
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Flhaminn'] = quest:progressEvent('processEvent070'),

            onFinish =
            {
                ['processEvent070'] = function(player, npc, activeQuest)
                    if quest:advanceHandler(quest:advance('calm:recovered', 60))(
                            player, npc, activeQuest) == 'applied' then
                        reloadZoneInPlace(player, bahamut.zone.ULDAH_209)
                    end
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 58
        end,

        [bahamut.zone.ULDAH] = quest:crowdEvent(
            {
                'Man0u1_Corguevais_Scene',
                'Man0u1_Linette_Scene',
                'Man0u1_Tyago_Moui',
                'Man0u1_Displeased_Dancer',
                'Man0u1_Nittma_Guttma',
                'Man0u1_Maudlin_Miner',
                'Man0u1_Monitoring_Miner',
                'Man0u1_Muscular_Miner',
            }, 'processEvent060_7'),
    },

    {
        check = function(player, prog)
            return prog == 60 or prog == 65
        end,

        -- onFinish answers both completion causes; a progressEvent push always
        -- parks, so only the coroutine-resume completion ever reaches it live.
        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Gate_Trig'] =
            {
                onPush = quest:progressEvent('contentsJoinAskInBasaClass'),
                -- The client's answer to the duty confirm arrives as the
                -- completion's trailing result; a decline just closes the event.
                onFinish = function(player, npc, activeQuest, eventName, cause, result)
                    if result ~= 1 then
                        player:endEvent()
                        return
                    end

                    local contentArea = quest:createContentArea(player, 'escort')
                    if contentArea == nil then
                        return
                    end

                    local director = contentArea:getContentDirector()
                    player:addDirector(director)
                    director:startDirector(false)
                    player:setLoginDirector(director)

                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent075')

                    -- The transition records after the last park so the slice that
                    -- carries it completes, instead of parking again on an
                    -- already-stamped slice. Retail reports 65 for the whole escort
                    -- (client journal row 18); a retry re-push already sits at 65,
                    -- so skip the redundant advance.
                    if activeQuest:getPhase() ~= 65 then
                        local applied = quest:advanceHandler(
                            quest:advance('escort:start', 65))(player, npc, activeQuest)
                        if applied ~= 'applied' and applied ~= 'alreadyApplied' then
                            player:endEvent()
                            return
                        end
                    end

                    player:endEvent()

                    -- Kick must ride the warp flush. Earlier delivery corrupts the notice record.
                    player:kickEvent(director, 'noticeEvent', true)

                    getWorldManager():changeZoneContent(player, contentArea, -34.500, 183.000, -68.900, -3.000, 16)
                end,
            },
        },
    },

    -- Rescue path only: the escort resume plays this action on arrival, so the public
    -- trigger fires only for a character already stranded at SEQ 70 in public 170.
    {
        check = function(player, prog)
            return prog == 70
        end,

        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Man0u1_Camp_Echo_Trig'] =
            {
                onPush = quest:progressEvent('processEvent080'),
                -- processEvent080 ends on an after-warp fade-in, so a warp must follow.
                onFinish = function(player)
                    player:endEvent()
                    getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 4, 15, 51.855, 200.027, -482.399, -2.953, bahamut.zone.CENTRAL_THANALAN)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 70
        end,

        [bahamut.zone.CENTRAL_THANALAN] = quest:crowdEvent(
            {
                'Man0u1_Corguevais_Echo',
                'Man0u1_Flhaminn_Echo',
                'Man0u1_Helpless_Hyur',
                'Man0u1_Malnourished_Midlander',
                'Man0u1_Untidy_Outlander',
            }, 'processEvent080_2',
            {
                ['Man0u1_Ascilia_Echo'] = quest:progressEvent('processEvent090'),

                onFinish =
                {
                    ['processEvent090'] = function(player, npc, activeQuest, eventName)
                        if eventName ~= 'processEvent090' then
                            return
                        end

                        if quest:advanceHandler(quest:advance('escort:arrival', 80))(
                                player, npc, activeQuest) == 'applied' then
                            player:endEvent()
                            getWorldManager():changeZone(player, nil, 0, 15, 34.800, 201.000, -480.500, -1.500, bahamut.zone.CENTRAL_THANALAN)
                        end
                    end,
                },
            }),
    },

    {
        check = function(player, prog)
            return prog == 80
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Man0u1_Stage_Trig'] = concernStageRoute,
            ['Flhaminn_Stage'] = concernStageRoute,
        },
    },

    {
        check = function(player, prog)
            return prog == 90
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Nogeloix'] = quest:progressEvent('processEvent210'),

            onFinish =
            {
                ['processEvent210'] = function(player, npc, activeQuest)
                    quest:advanceHandler(quest:advance('ward:reception', 95))(player, npc, activeQuest)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 95
        end,

        -- Ward_Door routes through the 209 -> 175 fallback.
        [bahamut.zone.ULDAH] = wardDoor,
    },

    {
        check = function(player, prog)
            return prog == 100
        end,

        [bahamut.zone.MARKET_WARDS] = wardRounds,
        [bahamut.zone.MARKET_WARDS_180] = wardRounds,
    },

    {
        check = function(player, prog)
            return prog == 100
        end,

        -- Nogeloix also routes through the 209 -> 175 fallback.
        [bahamut.zone.ULDAH] = wardRescue,
    },

    {
        check = function(player, prog)
            return prog == 105
        end,

        [bahamut.zone.MARKET_WARDS] = sickroomCrowd,
        [bahamut.zone.MARKET_WARDS_180] = sickroomCrowd,
    },

    {
        check = function(player, prog)
            return prog == 105 or prog == 110
        end,

        [bahamut.zone.MARKET_WARDS] = wardExit,
        [bahamut.zone.MARKET_WARDS_180] = wardExit,
    },

    {
        -- Arm only while the pearl is unlit so other Momodi routes remain eligible.
        check = function(player, prog, activeQuest)
            return prog == 105 and activeQuest:getNpcLsFrom() == 0
        end,

        -- The city rescue pointer also routes through the 209 -> 175 fallback.
        [bahamut.zone.ULDAH] = { ['Momodi'] = { onTrigger = momodiCallRescue } },
    },

    {
        check = function(player, prog)
            return prog == 110
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Momodi'] = quest:progressEvent('processEventComplete'),

            onFinish =
            {
                ['processEventComplete'] = function(player, npc, activeQuest)
                    -- Prog only advances from a completed slice: fire the reward
                    -- dialog's park before the transition records completion:event.
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
                    if quest:advanceHandler(quest:advance('completion:event', 111))(
                            player, npc, activeQuest) == 'applied' then
                        player:completeQuest(bahamut.quest.mainScenario.COURT_IN_THE_SANDS)
                    end
                end,
            },
        },
    },
}

return quest
