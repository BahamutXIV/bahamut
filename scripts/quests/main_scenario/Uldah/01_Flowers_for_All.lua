-----------------------------------
-- Quest: Flowers for All
-- Quest ID: 110009
-- Quest Actor: Man0u0
-- Wiki: https://bahamut.miraheze.org/wiki/Flowers_for_All
-- Seq 0:  Merchant Strip lessons
-- Seq 5:  Goobbue instance
-- Seq 10: Merchant Strip return
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.FLOWERS_FOR_ALL, 'Quest/QuestDirectorMan0u001')

quest.flags =
{
    Tutorial1Done = 0,
    Tutorial2Done = 1,
    TalkedToAscilia = 2,
    TalkedToYayatoki = 3,
    AsciliaLessonDone = 4,
    FarmhandLessonDone = 8,
    MistressLessonDone = 16,
}

quest.contentArea =
{
    path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
    actor = 'man0u01',
    content = 'SimpleContent30079',
}

-- The farmhand and the mistress light in turn, and neither before Ascilia's
-- opening talk has landed.
local function isFarmhandMarked(player)
    return quest:getFlag(player, 'TalkedToAscilia') and
        quest:getFlag(player, 'AsciliaLessonDone') and
        not quest:getFlag(player, 'FarmhandLessonDone')
end

local function isMistressMarked(player)
    return quest:getFlag(player, 'TalkedToAscilia') and
        quest:getFlag(player, 'FarmhandLessonDone') and
        not quest:getFlag(player, 'MistressLessonDone')
end

-- The three lessons open the strip door; Ascilia's opening talk is not part of
-- that word, which is what the icon and the door handler each read.
local function areLessonsDone(player)
    return quest:getFlag(player, 'AsciliaLessonDone') and
        quest:getFlag(player, 'FarmhandLessonDone') and
        quest:getFlag(player, 'MistressLessonDone')
end

local function isYayatokiMarked(player)
    return not quest:getFlag(player, 'TalkedToYayatoki')
end

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            bahamut.enpcClass.PAPALYMO,
            bahamut.enpcClass.WARBURTON,
            bahamut.enpcClass.RURURAJI,
            bahamut.enpcClass.BIG_BELLIED_BARKER,
            bahamut.enpcClass.DEBAUCHED_DEMONESS,
            bahamut.enpcClass.DAPPER_DAN,
            bahamut.enpcClass.LOUTISH_LAD,
            bahamut.enpcClass.TWITTERING_TOMBOY,
            bahamut.enpcClass.STOCKY_STRANGER,
            { enpc = bahamut.enpcClass.YDA,                  icon = bahamut.questIcon.MAP, push = true },
            {
                enpc = bahamut.enpcClass.ASCILIA,
                icon = bahamut.questIcon.MAP,
                when = function(player) return not quest:getFlag(player, 'AsciliaLessonDone') end,
                push = function(
                    player)
                    return not quest:getFlag(player, 'TalkedToAscilia')
                end,
            },
            { enpc = bahamut.enpcClass.FRETFUL_FARMHAND,     icon = bahamut.questIcon.MAP, when = isFarmhandMarked },
            { enpc = bahamut.enpcClass.GIL_DIGGING_MISTRESS, icon = bahamut.questIcon.MAP, when = isMistressMarked },
            {
                enpc = bahamut.enpcClass.ULDAH_EXIT_TRIGGER,
                icon = bahamut.questIcon.HIDE,
                when = areLessonsDone,
                talk = false,
                push = true,
            },
            { enpc = bahamut.enpcClass.OPENING_STOPER, talk = false, push = true },
        },

        markers =
        {
            -- Ascilia hands out the first lesson and takes the objective back
            -- for her follow-up, so her icon, push, and marker each answer a
            -- different flag.
            {
                marker = bahamut.journalMarker.flowersForAll.ASCILIA,
                when = function(player)
                    return quest:getFlag(player, 'TalkedToAscilia') and
                        not quest:getFlag(player, 'AsciliaLessonDone')
                end,
            },
            { marker = bahamut.journalMarker.flowersForAll.FRETFUL_FARMHAND,     when = isFarmhandMarked },
            { marker = bahamut.journalMarker.flowersForAll.GIL_DIGGING_MISTRESS, when = isMistressMarked },
        },
    },

    [10] =
    {
        enpcs =
        {
            bahamut.enpcClass.KEEN_EYED_MERCHANT,
            bahamut.enpcClass.HIGH_SPIRITED_FELLOW,
            bahamut.enpcClass.DISREPUTABLE_MIDLANDER,
            bahamut.enpcClass.LONG_LEGGED_LADY,
            bahamut.enpcClass.LARGE_LUNGED_LABORER,
            bahamut.enpcClass.TOOTH_GRINDING_TRAVELER,
            bahamut.enpcClass.FULL_LIPPED_FILLE,
            { enpc = bahamut.enpcClass.YAYATOKI,           icon = bahamut.questIcon.MAP,  when = isYayatokiMarked },
            { enpc = bahamut.enpcClass.ULDAH_EXIT_TRIGGER, talk = false,                  push = true },
            { enpc = bahamut.enpcClass.OPENING_EXIT,       icon = bahamut.questIcon.HIDE, talk = false,           push = true },
        },

        markers =
        {
            { marker = bahamut.journalMarker.flowersForAll.YAYATOKI, when = isYayatokiMarked },
            bahamut.journalMarker.flowersForAll.ADV_GUILD,
        },
    },
}

quest.openingTutorial =
{
    magicEvent = 'processTtrBtlMagic001',
    battleEvent = 'processTtrBtl001',
    followupEvent = 'processTtrBtl002',
    finalEvent = 'processEvent020',
    attentionValue = 3,
    flow = 'uldah',
    magicWaitInBranch = true,
    milestone = 'tutorial:complete',
    prog = { to = 10 },
    journal = { phase = 10 },
    onLeave = function(player)
        player:endEvent()
        player:getZone():contentFinished()
        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 3, 15, -22.810, 196.000, 87.820, 2.980, bahamut.zone.ULDAH)
    end,
    -- The Ul'dah flow's fight stages answer a delegate with no argument tail
    -- every other stage takes the client's three-nil shape.
    delegate = function(player, activeQuest, eventName, stage)
        if stage == 'battle' or stage == 'magic' then
            callClientFunction(player, 'delegateEvent', player, activeQuest, eventName)
        else
            callClientFunction(player, 'delegateEvent', player, activeQuest, eventName, nil, nil, nil)
        end
    end,
}

local function isTutorialDone(player)
    return quest:getFlag(player, 'TalkedToAscilia') and areLessonsDone(player)
end

-- Clear data and hand off silently. EventStart cannot advance Prog, and
-- tutorial:complete covers 0 -> 10.
local function startTutorialContent(player)
    quest:clearQuestData(player)
    player:endEvent()

    local contentArea = quest:createContentArea(player)
    if contentArea == nil then
        return
    end

    local director = contentArea:getContentDirector()
    director:startDirector(false)
    player:kickEvent(director, 'noticeEvent', true)
    player:setLoginDirector(director)
    getWorldManager():changeZoneContent(player, contentArea, -24.340, 192.000, 34.220, 0.780, 16)
end

-- A finished door hands off silently because EventStart has no Prog transition
-- slot. An unfinished door plays the block line and bounces instead.
local function stripDoorOnTrigger(player)
    if isTutorialDone(player) then
        startTutorialContent(player)
        return
    end

    bahamut.widgets.startTutorial(player)
    local action = quest:progressEvent('processTtrBlkNml001')
    bahamut.widgets.endTutorial(player)
    return action
end

-- Use the default spawn type for bounces. Sending 0x11 during an event
-- leaves the client waiting at the warp settle gate.
local function bounceToStrip(player)
    getWorldManager():movePlayerInZone(player, -22.810, 196.000, 87.820, 2.980)
end

local function bounceToPlaza(player)
    getWorldManager():movePlayerInZone(player, -0.300, 196.000, 116.000, -2.700)
end

-- The seq-10 door is shut for good, so its dialogue and bounce run in one action
-- on the static quest actor rather than through a completion.
local function exitDoorOnTrigger(player)
    -- getPos is zero-indexed: [2] is z ([3] is rotation).
    local posZ = player:getPos()[2]
    if posZ >= 71 and posZ <= 95 then
        callClientFunction(player, 'delegateEvent', player, getStaticActor('Man0u0'), 'processTtrBlkNml002')
        getWorldManager():movePlayerInZone(player, -22.810, 196.000, 87.820, 2.980)
    else
        callClientFunction(player, 'delegateEvent', player, getStaticActor('Man0u0'), 'processTtrBlkNml003')
        getWorldManager():movePlayerInZone(player, -0.300, 196.000, 116.000, -2.700)
    end
end

quest.nextQuest =
{
    currentQuestId = bahamut.quest.mainScenario.FLOWERS_FOR_ALL,
    nextQuestId = bahamut.quest.mainScenario.COURT_IN_THE_SANDS,
    nextActor = 'Man0u1',
    nextStartEvent = 'processEventMomodiStart',
    nextQuestText = bahamut.questText.courtInTheSands,
    warpIndex = 4,
    x = -75.242,
    y = 195.009,
    z = 74.572,
    rot = -0.046,
    zone = bahamut.zone.ULDAH,
}

local beginNextQuest = quest:beginNextQuest(quest.nextQuest)

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH_184] =
        {
            ['Ascilia'] =
            {
                onPush = quest:progressEvent('processTtrNomal002'),
                onTrigger = function(player)
                    if quest:getFlag(player, 'TalkedToAscilia') then
                        return quest:progressEvent('processTtrMini001')
                    end

                    return quest:progressEvent('processTtrNomal003')
                end,
            },

            ['Fretful_Farmhand'] =
            {
                onTrigger = function(player)
                    if quest:getFlag(player, 'FarmhandLessonDone') then
                        return quest:progressEvent('processTtrMini002')
                    end

                    return quest:progressEvent('processTtrMini002_first')
                end,
            },

            ['Gil_Digging_Mistress'] =
            {
                onTrigger = function(player)
                    if quest:getFlag(player, 'MistressLessonDone') then
                        return quest:progressEvent('processTtrMini003')
                    end

                    return quest:progressEvent('processTtrMini003_first')
                end,
            },

            ['Warburton'] = quest:progressEvent('processEvent000_3'),
            ['Rururaji'] = quest:progressEvent('processEvent000_13'),
            ['Big_Bellied_Barker'] = quest:progressEvent('processEvent000_6'),
            ['Debauched_Demoness'] = quest:progressEvent('processEvent000_8'),
            ['Dapper_Dan'] = quest:progressEvent('processEvent000_9'),
            ['Loutish_Lad'] = quest:progressEvent('processEvent000_10'),
            ['Twittering_Tomboy'] = quest:progressEvent('processEvent000_12'),
            ['Stocky_Stranger'] = quest:progressEvent('processEvent000_6_2'),
            ['Mumpish_Miqote'] = quest:progressEvent('processEvent020_6'),

            ['Exit_Trigger'] =
            {
                onTrigger = stripDoorOnTrigger,
                onPush = stripDoorOnTrigger,
            },

            onFinish =
            {
                ['processTtrNomal003'] = quest:setFlagAction('TalkedToAscilia'),
                ['processTtrMini001'] = quest:setFlagAction('AsciliaLessonDone'),
                ['processTtrMini002_first'] = quest:setFlagAction('FarmhandLessonDone'),
                ['processTtrMini003_first'] = quest:setFlagAction('MistressLessonDone'),
                ['processTtrBlkNml001'] = function(player)
                    getWorldManager():movePlayerInZone(player, -22.000, 196.000, 87.000, 2.400)
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Keen_Eyed_Merchant'] = quest:progressEvent('processEvent020_2'),
            ['High_Spirited_Fellow'] = quest:progressEvent('processEvent020_3'),
            ['Disreputable_Midlander'] = quest:progressEvent('processEvent020_4'),
            ['Long_Legged_Lady'] = quest:progressEvent('processEvent000_14'),
            ['Large_Lunged_Laborer'] = quest:progressEvent('processEtc003'),
            ['Tooth_Grinding_Traveler'] = quest:progressEvent('processEtc001'),
            ['Full_Lipped_Fille'] = quest:progressEvent('processEtc002'),
            -- The PA-3 doubles route through their zone scripts' hardcoded
            -- suffixed names, not npc.actorName, so these keys keep the suffix.
            ['Rururaji_MasterPast_3'] = quest:progressEvent('processEvent020_7'),
            ['Yayatoki_MasterPast_3'] = quest:progressEvent('processEvent020_8'),

            ['Exit_Trigger'] =
            {
                onTrigger = exitDoorOnTrigger,
                onPush = exitDoorOnTrigger,
            },

            -- The handoff plays processEventMomodiStart on the Man0u1 actor it
            -- just granted, so this route must not open one on Man0u0 first.
            -- The guild entry is a proximity push (the enpc declares talk =
            -- false); the talk form stays for a direct click on the door.
            ['Uldah_Opening_Exit'] =
            {
                onPush = beginNextQuest,
                onTrigger = beginNextQuest,
            },

            -- The blocker bounces stay NPC-scoped: a zone-level entry would
            -- bounce a second time when the client closes the dialogue.
            ['Blocker1'] =
            {
                onTrigger = quest:progressEvent('processTtrBlkNml002'),
                onPush = quest:progressEvent('processTtrBlkNml002'),
                onFinish = { ['processTtrBlkNml002'] = bounceToStrip },
            },

            ['Blocker2'] =
            {
                onTrigger = quest:progressEvent('processTtrBlkNml003'),
                onPush = quest:progressEvent('processTtrBlkNml003'),
                onFinish = { ['processTtrBlkNml003'] = bounceToPlaza },
            },

            onFinish =
            {
                ['processEvent020_8'] = quest:setFlagAction('TalkedToYayatoki'),
            },
        },
    },
}

return quest
