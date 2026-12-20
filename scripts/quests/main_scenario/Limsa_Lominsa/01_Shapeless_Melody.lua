-----------------------------------
-- Quest: Shapeless Melody
-- Quest ID: 110001
-- Quest Actor: Man0l0
-- Wiki: https://bahamut.miraheze.org/wiki/Shapeless_Melody
-- Seq 0:  the crossing to Limsa and Rostnsthal's tutorials
-- Seq 5:  the deck battle instance
-- Seq 10: Limsa Lominsa, then Hob sends the adventurer on
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.SHAPELESS_MELODY, 'Quest/QuestDirectorMan0l001')

quest.flags =
{
    OpeningTalkDone = 0,
    RostnsthalLessonDone = 4,
    VixenLessonDone = 8,
    BabyfacedLessonDone = 16,
}

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 10
end

quest.contentArea =
{
    path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
    actor = 'man0l01',
    content = 'SimpleContent30002',
}

-- Rostnsthal owns the objective until his first talk and takes it back once the
-- other two mini-tutorials are done, so his icon and his marker share this.
local function isRostnsthalMarked(player)
    return not quest:getFlag(player, 'OpeningTalkDone') or
        (quest:getFlag(player, 'VixenLessonDone') and
            quest:getFlag(player, 'BabyfacedLessonDone') and
            not quest:getFlag(player, 'RostnsthalLessonDone'))
end

local function isVixenMarked(player)
    return quest:getFlag(player, 'OpeningTalkDone') and
        not quest:getFlag(player, 'VixenLessonDone')
end

local function isBabyfacedMarked(player)
    return quest:getFlag(player, 'OpeningTalkDone') and
        not quest:getFlag(player, 'BabyfacedLessonDone')
end

local function areLessonsDone(player)
    return quest:getFlag(player, 'OpeningTalkDone') and
        quest:getFlag(player, 'RostnsthalLessonDone') and
        quest:getFlag(player, 'VixenLessonDone') and
        quest:getFlag(player, 'BabyfacedLessonDone')
end

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            bahamut.enpcClass.WELLTRAVELED_MERCHANT,
            bahamut.enpcClass.TIPSY_ADVENTURER,
            bahamut.enpcClass.CULTIVATED_TENDER,
            bahamut.enpcClass.ANXIOUS_ADVENTURER,
            bahamut.enpcClass.AUSTERE_ADVENTURER,
            bahamut.enpcClass.UNDIGNIFIED_ADVENTURER,
            bahamut.enpcClass.SHADOWY_TRAVELER,
            bahamut.enpcClass.ASTUTE_MERCHANT,
            bahamut.enpcClass.INDIFFERENT_PASSERBY,
            bahamut.enpcClass.PRATTLING_ADVENTURER,
            bahamut.enpcClass.LANKY_TRAVELER,
            bahamut.enpcClass.GRINNING_ADVENTURER,
            { enpc = bahamut.enpcClass.BABYFACED_ADVENTURER, icon = bahamut.questIcon.MAP, when = isBabyfacedMarked },
            { enpc = bahamut.enpcClass.VOLUPTUOUS_VIXEN,     icon = bahamut.questIcon.MAP, when = isVixenMarked },
            { enpc = bahamut.enpcClass.ROSTNSTHAL,           icon = bahamut.questIcon.MAP, when = isRostnsthalMarked, push = function(player) return not quest:getFlag(player, 'OpeningTalkDone') end },
            {
                enpc = bahamut.enpcClass.LIMSA_EXIT_TRIGGER,
                icon = bahamut.questIcon.HIDE,
                when = areLessonsDone,
                talk = false,
                push = areLessonsDone,
            },
        },

        markers =
        {
            { marker = bahamut.journalMarker.shapelessMelody.ROSTNSTHAL, when = isRostnsthalMarked },
            { marker = bahamut.journalMarker.shapelessMelody.VIXEN,      when = isVixenMarked },
            { marker = bahamut.journalMarker.shapelessMelody.BABYFACED,  when = isBabyfacedMarked },
            { marker = bahamut.journalMarker.shapelessMelody.EXIT_DOOR,  when = areLessonsDone },
        },
    },

    [10] =
    {
        enpcs =
        {
            bahamut.enpcClass.MUSCLEBOUND_DECKHAND,
            bahamut.enpcClass.PEARLYTOOTHED_PORTER,
            bahamut.enpcClass.UNDIGNIFIED_ADVENTURER,
            bahamut.enpcClass.WELLTRAVELED_MERCHANT,
            bahamut.enpcClass.VOLUPTUOUS_VIXEN,
            bahamut.enpcClass.LANKY_TRAVELER,
            bahamut.enpcClass.GERT,
            bahamut.enpcClass.LORHZANT,
            { enpc = bahamut.enpcClass.HOB,                icon = bahamut.questIcon.MAP },
            { enpc = bahamut.enpcClass.PRIVAREA_PAST_EXIT, talk = false,                push = true },
        },

        markers = { bahamut.journalMarker.shapelessMelody.HOB },
    },
}

-- The three Aurelias take the two escorts as targets and only the first of them
-- answers Stahlmann, which is the pairing the deck scene plays out. The ids are
-- the content script's spawn rows. An id the roster lacks engages nothing.
local function engageDeckBattle()
    local bnpcAurelia1 = bahamut.battleNpcSpawn.RHOTANO_SEA_193.FRENZIED_AURELIA_1
    local bnpcAurelia2 = bahamut.battleNpcSpawn.RHOTANO_SEA_193.FRENZIED_AURELIA_2
    local bnpcAurelia3 = bahamut.battleNpcSpawn.RHOTANO_SEA_193.FRENZIED_AURELIA_3
    local bnpcStahlmann = bahamut.battleNpcSpawn.RHOTANO_SEA_193.STHALMANN_1
    local bnpcYshtola = bahamut.battleNpcSpawn.RHOTANO_SEA_193.YSHTOLA_1

    local worldManager = getWorldManager()
    worldManager.engageContentBattleNpc(bnpcStahlmann, bnpcAurelia1)
    worldManager.engageContentBattleNpc(bnpcStahlmann, bnpcAurelia2)
    worldManager.engageContentBattleNpc(bnpcStahlmann, bnpcAurelia3)
    worldManager.engageContentBattleNpc(bnpcYshtola, bnpcAurelia2)
    worldManager.engageContentBattleNpc(bnpcYshtola, bnpcAurelia3)
    worldManager.engageContentBattleNpc(bnpcYshtola, bnpcAurelia1)
    worldManager.engageContentBattleNpc(bnpcAurelia1, bnpcStahlmann)
    worldManager.engageContentBattleNpc(bnpcAurelia2, 0)
    worldManager.engageContentBattleNpc(bnpcAurelia3, 0)
end

quest.openingTutorial =
{
    magicEvent = 'processTtrBtlMagic001',
    battleEvent = 'processTtrBtl001',
    followupEvent = 'processTtrBtl002',
    finalEvent = 'processEvent000_3',
    attentionValue = 1,
    flow = 'all',
    magicWaitInBranch = true,
    engageMagic = engageDeckBattle,
    engageBeforeTp = engageDeckBattle,
    milestone = 'tutorial:complete',
    prog = { to = 10 },
    journal = { phase = 10 },
    onLeave = function(player)
        player:endEvent()
        player:getZone():contentFinished()
        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 1, 15, -826.868, 6.000, 193.746, -0.008, bahamut.zone.LIMSA_LOMINSA_230)
    end,
    onReplay = function(player) player:endEvent() end,
    -- Only the followup delegate carries the trailing nil arguments; the rest of
    -- the crossing's events are delegated bare.
    delegate = function(player, activeQuest, eventName, stage)
        if stage == 'followup' then
            callClientFunction(player, 'delegateEvent', player, activeQuest, eventName, nil, nil, nil)
        else
            callClientFunction(player, 'delegateEvent', player, activeQuest, eventName)
        end
    end,
}

local function startDeckBattle(player, cause)
    -- The ask event yielded before this action, so both delegates and the journal
    -- write resolve the owned quest again; the parked handle may already be gone.
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.SHAPELESS_MELODY)
    if activeQuest == nil then
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent000_2', nil)
    player:endEvent()

    -- The second delegate may replace the runtime handle while it is parked, so
    -- the transition takes the player form and never the stale handle above.
    if player:getQuest(bahamut.quest.mainScenario.SHAPELESS_MELODY) == nil then
        return
    end

    local applied = quest:transition(player,
        {
            milestone = 'content:start',
            prog = { from = 0, to = 5 },
            journal = { phase = 5 },
            cause = cause,
        })
    if applied ~= 'applied' then
        return
    end

    local contentArea = quest:createContentArea(player)
    if contentArea == nil then
        player:endEvent()
        return
    end

    local director = contentArea:getContentDirector()
    player:addDirector(director)
    director:startDirector(false)
    player:kickEvent(director, 'noticeEvent', true)
    player:setLoginDirector(director)
    getWorldManager():changeZoneContent(player, contentArea, -5.000, 16.350, 6.000, 0.500, 16)
end

quest.nextQuest =
{
    currentQuestId = bahamut.quest.mainScenario.SHAPELESS_MELODY,
    nextQuestId = bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN,
    nextActor = 'Man0l1',
    nextStartEvent = 'processEvent010',
    nextQuestText = bahamut.questText.treasuresOfTheMain,
    warpIndex = 2,
    x = -459.620,
    y = 40.001,
    z = 196.370,
    rot = 2.011,
    zone = bahamut.zone.LIMSA_LOMINSA,
}

local beginNextQuest = quest:beginNextQuest(quest.nextQuest)

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0 and areLessonsDone(player)
        end,

        [bahamut.zone.RHOTANO_SEA_193] =
        {
            -- The Wench door is a proximity push, so the ask must answer the
            -- push hook; a bare action would only serve talks.
            ['Exit_Door'] =
            {
                onPush = quest:progressEvent('processEventNewRectAsk'),
                onTrigger = quest:progressEvent('processEventNewRectAsk'),
            },

            onFinish =
            {
                -- The client's answer to the ask arrives as the completion's
                -- trailing result; a decline leaves the event open for the
                -- zone's own dialogue to close.
                ['processEventNewRectAsk'] = function(player, npc, activeQuest, eventName, cause, result)
                    if result ~= 1 then
                        return
                    end

                    startDeckBattle(player, cause)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 0 and not quest:getFlag(player, 'OpeningTalkDone')
        end,

        [bahamut.zone.RHOTANO_SEA_193] =
        {
            ['Rostnsthal'] =
            {
                onPush = quest:progressEvent('processTtrNomal002'),
                onTrigger = quest:progressEvent('processTtrNomal003'),
            },

            onFinish =
            {
                ['processTtrNomal003'] = quest:setFlagAction('OpeningTalkDone'),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 0 and quest:getFlag(player, 'OpeningTalkDone') and
                not quest:getFlag(player, 'RostnsthalLessonDone')
        end,

        [bahamut.zone.RHOTANO_SEA_193] =
        {
            ['Rostnsthal'] = quest:progressEvent('processTtrMini001'),

            onFinish =
            {
                ['processTtrMini001'] = quest:setFlagAction('RostnsthalLessonDone'),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 0 and quest:getFlag(player, 'OpeningTalkDone') and
                quest:getFlag(player, 'RostnsthalLessonDone')
        end,

        [bahamut.zone.RHOTANO_SEA_193] =
        {
            ['Rostnsthal'] = quest:progressEvent('processTtrMini001'),
        },
    },

    {
        check = function(player, prog)
            return prog == 0 and isVixenMarked(player)
        end,

        [bahamut.zone.RHOTANO_SEA_193] =
        {
            ['Voluptuous_Vixen'] = quest:progressEvent('processTtrMini002'),

            onFinish =
            {
                ['processTtrMini002'] = quest:setFlagAction('VixenLessonDone'),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 0 and quest:getFlag(player, 'OpeningTalkDone') and
                quest:getFlag(player, 'VixenLessonDone')
        end,

        [bahamut.zone.RHOTANO_SEA_193] =
        {
            ['Voluptuous_Vixen'] = quest:progressEvent('processEvent000_13'),
        },
    },

    {
        check = function(player, prog)
            return prog == 0 and isBabyfacedMarked(player)
        end,

        [bahamut.zone.RHOTANO_SEA_193] =
        {
            ['Baby_Faced_Adventurer'] = quest:progressEvent('processTtrMini003'),

            onFinish =
            {
                ['processTtrMini003'] = quest:setFlagAction('BabyfacedLessonDone'),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 0 and quest:getFlag(player, 'OpeningTalkDone') and
                quest:getFlag(player, 'BabyfacedLessonDone')
        end,

        [bahamut.zone.RHOTANO_SEA_193] =
        {
            ['Baby_Faced_Adventurer'] = quest:progressEvent('processEvent000_8'),
        },
    },

    -- Keep crossing chatter on the quest so zone actors do not own journal state.
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.RHOTANO_SEA_193] =
        {
            ['Well_Traveled_Merchant'] = quest:progressEvent('processEvent000_4'),
            ['Tipsy_Adventurer'] = quest:progressEvent('processEvent000_5'),
            ['Cultivated_Tender'] = quest:progressEvent('processEvent000_6'),
            ['Anxious_Adventurer'] = quest:progressEvent('processEvent000_7'),
            ['Austere_Adventurer'] = quest:progressEvent('processEvent000_9'),
            ['Undignified_Adventurer'] = quest:progressEvent('processEvent000_10'),
            ['Shadowy_Traveler'] = quest:progressEvent('processEvent000_11'),
            ['Astute_Merchant'] = quest:progressEvent('processEvent000_12'),
            ['Indifferent_Passerby'] = quest:progressEvent('processEvent000_14'),
            ['Prattling_Adventurer'] = quest:progressEvent('processEvent000_15'),
            ['Lanky_Traveler'] = quest:progressEvent('processEvent000_16'),
            ['Grinning_Adventurer'] = quest:progressEvent('processEvent000_17'),
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Muscle_Bound_Deckhand'] = quest:progressEvent('processEvent020_2'),
            ['Pearly_Toothed_Porter'] = quest:progressEvent('processEvent020_3'),
            ['Undignified_Adventurer'] = quest:progressEvent('processEvent020_5'),
            ['Well_Traveled_Merchant'] = quest:progressEvent('processEvent020_7'),
            ['Voluptuous_Vixen'] = quest:progressEvent('processEvent020_6'),
            ['Lanky_Traveler'] = quest:progressEvent('processEvent020_8'),
            ['Gert'] = quest:progressEvent('processEvent020_10'),
            ['Lorhzant'] = quest:progressEvent('processEvent020_11'),
            ['Hob'] = quest:progressEvent('processEvent020_9'),

            onFinish =
            {
                -- The client's answer to the ask arrives as the completion's
                -- trailing result; a decline leaves the event open for the
                -- zone's own dialogue to close.
                ['processEvent020_9'] = function(player, npc, activeQuest, eventName, cause, result)
                    if result ~= 1 then
                        return
                    end

                    beginNextQuest(player, cause)
                end,
            },
        },

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Muscle_Bound_Deckhand'] = quest:progressEvent('processEvent020_2'),
            ['Pearly_Toothed_Porter'] = quest:progressEvent('processEvent020_3'),
            ['Undignified_Adventurer'] = quest:progressEvent('processEvent020_5'),
            ['Well_Traveled_Merchant'] = quest:progressEvent('processEvent020_7'),
            ['Voluptuous_Vixen'] = quest:progressEvent('processEvent020_6'),
            ['Lanky_Traveler'] = quest:progressEvent('processEvent020_8'),
            ['Gert'] = quest:progressEvent('processEvent020_10'),
            ['Lorhzant'] = quest:progressEvent('processEvent020_11'),
            ['Hob_MasterPast_1'] = quest:progressEvent('processEvent020_9'),

            onFinish =
            {
                -- The client's answer to the ask arrives as the completion's
                -- trailing result; a decline leaves the event open for the
                -- zone's own dialogue to close.
                ['processEvent020_9'] = function(player, npc, activeQuest, eventName, cause, result)
                    if result ~= 1 then
                        return
                    end

                    beginNextQuest(player, cause)
                end,
            },
        },
    },
}

return quest
