-----------------------------------
-- Quest: Golden Sacrifices
-- Quest ID: 110011
-- Quest Actor: Man1u0
-- Wiki: https://bahamut.miraheze.org/wiki/Golden_Sacrifices
-- Seq 65535: offered by Momodi
-- Seq 0: Momodi's errand in the Quicksand echo
-- Seq 5: Gagaruna's briefing outside the Platinum Mirage
-- Seq 10: the Platinum Mirage lobby and the gambling hall door
-- Seq 15: Thancred's accusation in the gambling room
-- Seq 20: Momodi's linkpearl about the accusation
-- Seq 25: Deaustie's lead at the Weavers' Guild
-- Seq 28: F'lhaminn's rehearsal at the natural bridge
-- Seq 30: the natural-bridge crossing
-- Seq 35: Ascilia's roadside meeting in the Thanalan echo
-- Seq 40: Momodi's linkpearl about the thaumaturges
-- Seq 45: Yayake's handoff at the Thaumaturges' Guild
-- Seq 50: the funeral hall and the thaumaturges' commune
-- Seq 55: Niellefresne's testimony
-- Seq 60: the funeral-hall farewell
-- Seq 65: Momodi's closing linkpearl
-- Seq 70: Momodi's reward at the Quicksand
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.GOLDEN_SACRIFICES)

quest.rewards =
{
    -- 300 exp + 15000 gil per the client's quest_new_reward.csv row 110011.
    ['completion:event'] = { exp = 300, gil = 15000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.COURT_IN_THE_SANDS)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 70
end

-- Every line here answers in place and never moves the journal. The reminder
-- owners follow the client's own man1u0 text sheet, crowd and named NPC alike.
local chatterByPhase =
{
    [0] =
    {
        [bahamut.enpcClass.RUMINATING_ELEZEN] = 'processEvent000_2',
        [bahamut.enpcClass.WELL_DRESSED_MIDLANDER] = 'processEvent000_3',
        [bahamut.enpcClass.QUEERLY_COORDINATED_LALAFELL] = 'processEvent000_4',
        [bahamut.enpcClass.SILVER_HAIRED_SEDUCTRESS] = 'processEvent000_5',
        [bahamut.enpcClass.WAXEN_FACED_WIDOWER] = 'processEvent000_6',
        [bahamut.enpcClass.LUMBERING_LALAFELL] = 'processEvent000_7',
    },

    [5] =
    {
        [bahamut.enpcClass.MOMODI] = 'processEvent010_2',
        [bahamut.enpcClass.QATA_NELHAH] = 'processEvent010_3',
        [bahamut.enpcClass.MAMMET] = 'processEvent010_4',
    },

    [10] =
    {
        [bahamut.enpcClass.MOMODI] = 'processEvent010_2',
        [bahamut.enpcClass.GAGARUNA] = 'processEvent015_2',
        [bahamut.enpcClass.QATA_NELHAH] = 'processEvent015_3',
        [bahamut.enpcClass.MAMMET] = 'processEvent015_4',
        [bahamut.enpcClass.KOCHACHA] = 'processEvent015_5',
        [bahamut.enpcClass.PATIENT_CROW] = 'processEvent015_6',
        [bahamut.enpcClass.GWENOLIE] = 'processEvent015_7',
        [bahamut.enpcClass.RAGINHART] = 'processEvent015_8',
    },

    [15] =
    {
        [bahamut.enpcClass.GREINFARR] = 'processEvent020_2',
        [bahamut.enpcClass.FLHAMINN] = 'processEvent020_3',
        [bahamut.enpcClass.QOQOBA] = 'processEvent020_4',
        [bahamut.enpcClass.CORGUEVAIS_SCENE] = 'processEvent020_5',
        [bahamut.enpcClass.POPOKKULI_MIRAGE] = 'processEvent020_6',
        [bahamut.enpcClass.SESERUKKA_MIRAGE] = 'processEvent020_7',
        [bahamut.enpcClass.NIELLE_FRESNE] = 'processEvent020_8',
    },

    [20] =
    {
        [bahamut.enpcClass.GAGARUNA] = 'processEvent021_2',
        [bahamut.enpcClass.MOMODI] = 'processEvent025_2',
    },

    [25] =
    {
        [bahamut.enpcClass.GAGARUNA] = 'processEvent021_2',
        [bahamut.enpcClass.MOMODI] = 'processEvent025_2',
    },

    -- Momodi's 1000_2 line names the flower the adventurer sold, so it covers
    -- the stretch from Deaustie's lead to Ascilia's roadside scene.
    [28] =
    {
        [bahamut.enpcClass.DEAUSTIE] = 'processEvent028_2',
        [bahamut.enpcClass.MOMODI] = 'processEvent1000_2',
    },

    [30] =
    {
        [bahamut.enpcClass.DEAUSTIE] = 'processEvent028_2',
        [bahamut.enpcClass.MOMODI] = 'processEvent1000_2',
    },

    [35] =
    {
        [bahamut.enpcClass.DEAUSTIE] = 'processEvent028_2',
        [bahamut.enpcClass.FLHAMINN] = 'processEvent040_2',
        [bahamut.enpcClass.MOMODI] = 'processEvent1000_2',
    },

    [40] =
    {
        [bahamut.enpcClass.GEGEISSA] = 'processEvent055_2',
    },

    [45] =
    {
        [bahamut.enpcClass.GEGEISSA] = 'processEvent055_2',
    },

    [55] =
    {
        [bahamut.enpcClass.THANCRED] = 'processEvent070_2',
        [bahamut.enpcClass.SWOLLEN_EYED_STRUMPET] = 'processEvent070_3',
        [bahamut.enpcClass.SINETTE] = 'processEvent070_4',
        [bahamut.enpcClass.ZSSAPA] = 'processEvent070_5',
        [bahamut.enpcClass.DOWNCAST_DERELICT] = 'processEvent070_6',
        [bahamut.enpcClass.AILING_ROEGADYN] = 'processEvent070_7',
    },

    [60] =
    {
        [bahamut.enpcClass.THANCRED] = 'processEvent070_2',
        [bahamut.enpcClass.SWOLLEN_EYED_STRUMPET] = 'processEvent070_3',
        [bahamut.enpcClass.SINETTE] = 'processEvent070_4',
        [bahamut.enpcClass.ZSSAPA] = 'processEvent070_5',
        [bahamut.enpcClass.DOWNCAST_DERELICT] = 'processEvent070_6',
        [bahamut.enpcClass.AILING_ROEGADYN] = 'processEvent070_7',
        [bahamut.enpcClass.NIELLE_FRESNE] = 'processEvent080_2',
    },

    [65] =
    {
        [bahamut.enpcClass.YAYAKE] = 'processEvent090_2',
        [bahamut.enpcClass.GOGOFU] = 'processEvent1000_4',
    },

    [70] =
    {
        [bahamut.enpcClass.YAYAKE] = 'processEvent090_2',
        [bahamut.enpcClass.GOGOFU] = 'processEvent1000_4',
    },
}

local isInEcho = quest.inPrivateArea
local isOutOfEcho = quest.outOfPrivateArea

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.MOMODI, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.RUMINATING_ELEZEN,
            bahamut.enpcClass.WELL_DRESSED_MIDLANDER,
            bahamut.enpcClass.QUEERLY_COORDINATED_LALAFELL,
            bahamut.enpcClass.SILVER_HAIRED_SEDUCTRESS,
            bahamut.enpcClass.WAXEN_FACED_WIDOWER,
            bahamut.enpcClass.LUMBERING_LALAFELL,
        },

        markers = { bahamut.journalMarker.goldenSacrifices.MOMODI },
    },

    [5] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.GAGARUNA, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.MOMODI,
            bahamut.enpcClass.QATA_NELHAH,
            bahamut.enpcClass.MAMMET,
        },

        markers = { bahamut.journalMarker.goldenSacrifices.GAGARUNA },
    },

    [10] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.GAMBLING_HALL_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.GAMBLING_ROOM_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.MOMODI,
            bahamut.enpcClass.GAGARUNA,
            bahamut.enpcClass.QATA_NELHAH,
            bahamut.enpcClass.MAMMET,
            bahamut.enpcClass.KOCHACHA,
            bahamut.enpcClass.PATIENT_CROW,
            bahamut.enpcClass.GWENOLIE,
            bahamut.enpcClass.RAGINHART,
        },

        markers = { bahamut.journalMarker.goldenSacrifices.GAMBLING_HALL },
    },

    [15] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.THANCRED,              icon = bahamut.questIcon.MAP },
            { enpc = bahamut.enpcClass.GAMBLING_HALL_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.GREINFARR,
            bahamut.enpcClass.FLHAMINN,
            bahamut.enpcClass.QOQOBA,
            bahamut.enpcClass.CORGUEVAIS_SCENE,
            bahamut.enpcClass.POPOKKULI_MIRAGE,
            bahamut.enpcClass.SESERUKKA_MIRAGE,
            bahamut.enpcClass.NIELLE_FRESNE,
        },

        -- Outside the echo the journal points back at the gambling hall doors.
        markers =
        {
            { marker = bahamut.journalMarker.goldenSacrifices.THANCRED,      when = isInEcho },
            { marker = bahamut.journalMarker.goldenSacrifices.GAMBLING_HALL, when = isOutOfEcho },
        },
    },

    -- The pearl carries this phase, so only its spoken twins are armed.
    [20] =
    {
        enpcs =
        {
            bahamut.enpcClass.MOMODI,
            bahamut.enpcClass.GAGARUNA,
        },
    },

    [25] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.DEAUSTIE, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.MOMODI,
            bahamut.enpcClass.GAGARUNA,
        },

        markers = { bahamut.journalMarker.goldenSacrifices.DEAUSTIE },
    },

    [28] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.FLHAMINN_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.DEAUSTIE,
            bahamut.enpcClass.MOMODI,
        },

        markers = { bahamut.journalMarker.goldenSacrifices.NATURAL_BRIDGE },
    },

    [30] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.NATURAL_BRIDGE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.DEAUSTIE,
            bahamut.enpcClass.MOMODI,
        },

        markers = { bahamut.journalMarker.goldenSacrifices.NATURAL_BRIDGE },
    },

    [35] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ASCILIA,                icon = bahamut.questIcon.MAP },
            { enpc = bahamut.enpcClass.FLHAMINN_TRIGGER,       icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.NATURAL_BRIDGE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.FLHAMINN,
            bahamut.enpcClass.DEAUSTIE,
            bahamut.enpcClass.MOMODI,
        },

        markers =
        {
            { marker = bahamut.journalMarker.goldenSacrifices.ASCILIA,        when = isInEcho },
            { marker = bahamut.journalMarker.goldenSacrifices.NATURAL_BRIDGE, when = isOutOfEcho },
        },
    },

    [40] =
    {
        enpcs =
        {
            bahamut.enpcClass.GEGEISSA,
        },
    },

    [45] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.YAYAKE, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.GEGEISSA,
        },

        markers = { bahamut.journalMarker.goldenSacrifices.YAYAKE },
    },

    [50] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.THAUMATURGE_TRIGGER,      icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.THAUMATURGE_HALL_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            -- Yayake stands only in the public zone, so this row is the
            -- escaped adventurer's way back into the funeral hall.
            { enpc = bahamut.enpcClass.YAYAKE,                   icon = bahamut.questIcon.MAP },
        },

        markers =
        {
            { marker = bahamut.journalMarker.goldenSacrifices.FUNERAL_HALL, when = isInEcho },
            { marker = bahamut.journalMarker.goldenSacrifices.YAYAKE,       when = isOutOfEcho },
        },
    },

    [55] =
    {
        enpcs =
        {
            -- The circle stays armed across the testimony so the farewell push
            -- re-fires without a disable and re-enable on the same actor.
            { enpc = bahamut.enpcClass.THAUMATURGE_TRIGGER,      icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.THAUMATURGE_HALL_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.NIELLE_FRESNE,            icon = bahamut.questIcon.MAP },
            { enpc = bahamut.enpcClass.YAYAKE,                   icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.THANCRED,
            bahamut.enpcClass.SWOLLEN_EYED_STRUMPET,
            bahamut.enpcClass.SINETTE,
            bahamut.enpcClass.ZSSAPA,
            bahamut.enpcClass.DOWNCAST_DERELICT,
            bahamut.enpcClass.AILING_ROEGADYN,
        },

        markers =
        {
            { marker = bahamut.journalMarker.goldenSacrifices.NIELLE_FRESNE, when = isInEcho },
            { marker = bahamut.journalMarker.goldenSacrifices.YAYAKE,        when = isOutOfEcho },
        },
    },

    [60] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.THAUMATURGE_TRIGGER,      icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.THAUMATURGE_HALL_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.YAYAKE,                   icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.NIELLE_FRESNE,
            bahamut.enpcClass.THANCRED,
            bahamut.enpcClass.SWOLLEN_EYED_STRUMPET,
            bahamut.enpcClass.SINETTE,
            bahamut.enpcClass.ZSSAPA,
            bahamut.enpcClass.DOWNCAST_DERELICT,
            bahamut.enpcClass.AILING_ROEGADYN,
        },

        markers =
        {
            { marker = bahamut.journalMarker.goldenSacrifices.FUNERAL_HALL, when = isInEcho },
            { marker = bahamut.journalMarker.goldenSacrifices.YAYAKE,       when = isOutOfEcho },
        },
    },

    [65] =
    {
        enpcs =
        {
            bahamut.enpcClass.YAYAKE,
            bahamut.enpcClass.GOGOFU,
        },
    },

    [70] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.MOMODI, icon = bahamut.questIcon.PLATE },
            bahamut.enpcClass.YAYAKE,
            bahamut.enpcClass.GOGOFU,
        },

        markers = { bahamut.journalMarker.goldenSacrifices.MOMODI },
    },
}

local npcLsMsgMirage = { 73, 74, 200 }

local npcLsMsgOssuary = { 114, 115, 116, 117 }

local npcLsMsgQuicksand = { 160 }

-- A pearl call is readable at the phase that armed it and at the phase its
-- read advances to, so both phases select the same pack.
quest.npcLsFlow =
{
    sender = bahamut.displayName.MOMODI,
    packs =
    {
        [20] = npcLsMsgMirage,
        [25] = npcLsMsgMirage,
        [40] = npcLsMsgOssuary,
        [45] = npcLsMsgOssuary,
        [65] = npcLsMsgQuicksand,
        [70] = npcLsMsgQuicksand,
    },
    advances =
    {
        [20] = { to = 25, milestone = 'linkshell:025' },
        [40] = { to = 45, milestone = 'linkshell:045' },
        [65] = { to = 70, milestone = 'linkshell:070' },
    },
}

-- The Quicksand echo replays from its opening scene, so an adventurer who
-- walks out re-enters through Momodi without moving the journal.
local function replayMomodiOpening(player, activeQuest)
    quest:delegate(player, activeQuest, 'processEventMomodiStart')
    player:endEvent()
    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 0, -73.811, 195.000, 78.759, -0.448)
end

-- The door class asks the client's own move question before it moves anyone,
-- and this route answers ahead of the door template, so the ask is replayed here.
local function moveThroughGamblingHallDoor(player, privateAreaLevel, x, y, z, rotation)
    local choice = callClientFunction(player, 'eventDoorMoveAsk')
    if choice == 1 then
        player:endEvent()
        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', privateAreaLevel, 15, x, y, z, rotation, bahamut.zone.MERCHANTS_WARD)
        return
    end

    player:endEvent()
end

-- Yayake keeps her post outside the Ossuary, so a talk from the public zone
-- replays the hand-off scene and puts the adventurer back in the funeral hall.
local function replayYayakeHall(player, activeQuest)
    quest:delegate(player, activeQuest, 'processEvent060')
    player:endEvent()
    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 4, -344.473, 206.000, 243.186, 1.704)
end

quest.onStart = function(player, activeQuest)
    player:endEvent()
    local result = quest:transition(player,
        {
            milestone = 'quest:start',
            prog = { from = quest:getProg(player), to = 0 },
            journal = { phase = 0 },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(activeQuest)
    end

    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 0, -73.811, 195.000, 78.759, -0.448)
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()
    local advanced = false

    if sequence == 10 then
        if classId == bahamut.enpcClass.GAMBLING_HALL_TRIGGER then
            moveThroughGamblingHallDoor(player, 6, -204.944, 0.000, -159.944, 1.591)
            return
        elseif classId == bahamut.enpcClass.GAMBLING_ROOM_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent020')
            player:endEvent()
            quest:advanceTo(player, 15, 'mirage:room')
            getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 7, 15, -134.301, 1.000, -159.996, 1.581, bahamut.zone.MERCHANTS_WARD)
            return
        end
    elseif sequence == 15 then
        if classId == bahamut.enpcClass.GAMBLING_HALL_TRIGGER then
            moveThroughGamblingHallDoor(player, 7, -134.301, 1.000, -159.996, 1.581)
            return
        end
    elseif sequence == 28 then
        if classId == bahamut.enpcClass.FLHAMINN_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent030')
            advanced = quest:advanceTo(player, 30, 'flhaminn:rehearsal') == 'applied'
        end
    elseif sequence == 30 then
        if classId == bahamut.enpcClass.NATURAL_BRIDGE_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent040')
            player:endEvent()
            quest:advanceTo(player, 35, 'bridge:crossing')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 0, 290.640, 245.201, -875.147, 2.315)
            return
        end

        -- Both Thanalan triggers stay armed here, so an adventurer who leaves the
        -- echo replays the scene that leads back into it.
    elseif sequence == 35 then
        if classId == bahamut.enpcClass.FLHAMINN_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent030')
        elseif classId == bahamut.enpcClass.NATURAL_BRIDGE_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent040')
            player:endEvent()
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 0, 290.640, 245.201, -875.147, 2.315)
            return
        end
    elseif sequence == 50 then
        if classId == bahamut.enpcClass.THAUMATURGE_TRIGGER or
            classId == bahamut.enpcClass.THAUMATURGE_HALL_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent070')
            player:endEvent()
            quest:advanceTo(player, 55, 'ossuary:commune')
            getWorldManager():warpToPosition(player, -294.941, 206.000, 231.882, -1.567)
            return
        end
    elseif sequence == 60 then
        if classId == bahamut.enpcClass.THAUMATURGE_TRIGGER or
            classId == bahamut.enpcClass.THAUMATURGE_HALL_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent090')
            activeQuest:newNpcLsMsg(1)
            player:endEvent()
            quest:advanceTo(player, 65, 'ossuary:farewell')
            getWorldManager():warpToPublicArea(player, -294.941, 206.000, 231.882, -1.567)
            return
        end
    end

    player:endEvent()
    if not advanced then
        activeQuest:updateENpcs()
    end
end

quest.onTalk = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()
    local advanced = false

    if sequence == 0 and classId == bahamut.enpcClass.MOMODI then
        if isOutOfEcho(player) then
            replayMomodiOpening(player, activeQuest)
            return
        end

        quest:delegate(player, activeQuest, 'processEvent010')
        player:endEvent()
        quest:advanceTo(player, 5, 'momodi:crowd')
        getWorldManager():warpToPublicArea(player)
        return
    elseif sequence == 5 and classId == bahamut.enpcClass.GAGARUNA then
        quest:delegate(player, activeQuest, 'processEvent015')
        advanced = quest:advanceTo(player, 10, 'gagaruna:briefing') == 'applied'
    elseif sequence == 15 and classId == bahamut.enpcClass.THANCRED then
        quest:delegate(player, activeQuest, 'processEvent021')
        activeQuest:newNpcLsMsg(1)
        player:endEvent()
        quest:advanceTo(player, 20, 'thancred:accusation')
        getWorldManager():changeZone(player, nil, 0, 15, -149.812, 185.454, 123.459, 2.411, bahamut.zone.ULDAH)
        return
    elseif sequence == 25 and classId == bahamut.enpcClass.DEAUSTIE then
        quest:delegate(player, activeQuest, 'processEvent028')
        advanced = quest:advanceTo(player, 28, 'deaustie:lead') == 'applied'
    elseif sequence == 35 and classId == bahamut.enpcClass.ASCILIA then
        quest:delegate(player, activeQuest, 'processEvent050')
        activeQuest:newNpcLsMsg(1)
        player:endEvent()
        quest:advanceTo(player, 40, 'ascilia:roadside')
        getWorldManager():warpToPublicArea(player, 314.750, 247.899, -894.000, 2.363)
        return
    elseif sequence == 45 and classId == bahamut.enpcClass.YAYAKE then
        quest:delegate(player, activeQuest, 'processEvent060')
        player:endEvent()
        quest:advanceTo(player, 50, 'yayake:ossuary')
        getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 4, -344.473, 206.000, 243.186, 1.704)
        return
    elseif classId == bahamut.enpcClass.YAYAKE and
        (sequence == 50 or sequence == 55 or sequence == 60) then
        replayYayakeHall(player, activeQuest)
        return
    elseif sequence == 55 and classId == bahamut.enpcClass.NIELLE_FRESNE then
        quest:delegate(player, activeQuest, 'processEvent080')
        advanced = quest:advanceTo(player, 60, 'niellefresne:testimony') == 'applied'
    else
        quest:delegateChatter(player, activeQuest, classId, chatterByPhase[sequence])
    end

    player:endEvent()
    if not advanced then
        activeQuest:updateENpcs()
    end
end

local completeForMomodi = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 75 },
        journal = { phase = 75 },
    })

local function momodiTurnInOnFinish(player, npc, activeQuest)
    -- Apply the transition only after the reward dialog resumes.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    if completeForMomodi(player, npc, activeQuest) == 'applied' then
        player:completeQuest(bahamut.quest.mainScenario.GOLDEN_SACRIFICES)
    end
end

local acceptFromMomodi = quest:chainOffer('processEventMomodiStart', 'Man1u0')

quest.offers =
{
    {
        -- Momodi also offers Calamity Cometh once this leg closes.
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.ULDAH] =
        {
            ['Momodi'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromMomodi,
            },
        },
    },
}

quest.sections =
{
    -- Momodi pays out the tale at the Quicksand. ACTIVE keeps the turn-in
    -- above Cutthroat Prices, which holds DEFAULT on this same Momodi bucket.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 70
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Momodi'] = quest:progressEvent('processEvent100'),

            onFinish =
            {
                ['processEvent100'] = momodiTurnInOnFinish,
            },
        },
    },
}

return quest
