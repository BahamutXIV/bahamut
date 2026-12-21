-----------------------------------
-- Quest: Futures Perfect
-- Quest ID: 110019
-- Quest Actor: Man406
-- Wiki: https://bahamut.miraheze.org/wiki/Futures_Perfect
-- Seq 0: the holder after Of Men They Sing. The Path pearl and the Hall door offer. Journal phase 1
-- Seq 5: accepted. The Hall of the First Step briefing, six Resistance talks. Journal phase 0
-- Seq 10: after man40610. The captain's farewell. Journal phase 5
-- Seq 15: the lobby. The Camp Revenant's Toll duty ask. Journal phase 10
-- Seq 20: the Mor Dhona duty: the track, the ambush, the cannon and the flight. Journal phase 15
-- Seq 25: the cave of the children. Journal phase 20
-- Seq 30: the camp aftermath and the report to Tataru. Journal phase 25
-- Seq 31: the completion transition inside the reward notice
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.FUTURES_PERFECT, 'Quest/QuestDirectorMan40601')

quest.flags =
{
    CaptainBriefed = 0,
    BrutishBriefed = 1,
    StrappingBriefed = 2,
    CarewornBriefed = 3,
    DispassionateBriefed = 4,
    HardenedBriefed = 5,
    CampSceneSeen = 6,
    -- The waiter sets this after MAN40625 and the field tick opens the fight on it.
    AmbushSeen = 7,
    RewardSceneSeen = 8,
}

quest.rewards =
{
    -- 46000 exp per xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv:20,
    -- 138000 gil per the client's quest_new_reward.csv row 110019.
    ['completion:event'] = { exp = 46000, gil = 138000 },
}

-- Of Men They Sing's payout grants this quest, so no offer consults this.
quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.OF_MEN_THEY_SING)
end

-- The engine prints "objectives complete!" (25225) whenever this answers true after a
-- quest write, and no retail recording of this quest shows it.
quest.canCompleteQuest = function(player)
    return false
end

-- The three Mor Dhona areas name no source: each is created from the player's zone, so the
-- cave and the aftermath are reachable from inside the area before them.
quest.contentAreas =
{
    hall =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man40601',
        content = 'SimpleContentMan40601',
        contentZoneId = bahamut.zone.MERCHANTS_WARD,
        director = 'Quest/QuestDirectorEventMan40601',
        from = 'currentArea',
    },
    field =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man40602',
        content = 'SimpleContentMan40602',
        contentZoneId = bahamut.zone.MOR_DHONA,
    },
    cave =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man40603',
        content = 'SimpleContentMan40603',
        contentZoneId = bahamut.zone.MOR_DHONA,
    },
    aftermath =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man40604',
        content = 'SimpleContentMan40604',
        contentZoneId = bahamut.zone.MOR_DHONA,
        director = 'Quest/QuestDirectorEventMan40602',
    },
}

-- Tataru's public spawn and the two past copies of the Sands share the report route.
quest.npcAliases =
{
    Tataru = { 'Merchward_Tataru', 'Man206_Ws_Tataru', 'Man300_Ws_Tataru' },
}

-- The Hall landing is the public office-door point (Together We Stand's office door).
local hallLanding = { x = -126.200, y = 1.200, z = -160.000, rot = 1.600 }
-- The lobby side of the Hall door, where man40615 lands (Together We Stand's east door).
local officeHall = { x = -142.750, y = 1.000, z = -160.000, rot = -1.600 }
-- The public solar a declined or under-level door walks into. The ward copy's floor is 1.5.
local solar = { x = -126.200, y = 1.200, z = -160.000, rot = 1.600 }
local peasantsWardSolarY = 1.5
-- The man40620 PC mark (xivl-decomp:docs/resource/man406-scene-actor-records.md), the camp
-- trigger's centre: a CALIBRATION duty landing.
local fieldLanding = { x = -218.470, y = 18.542, z = -666.627, rot = -2.817 }
-- The man40645 PC mark (xivl-decomp:docs/resource/man406-scene-actor-records.md).
local caveLanding = { x = 265.470, y = 56.408, z = -799.867, rot = -1.654 }
-- The man40650 wake mark (xivl-decomp:docs/resource/man406-scene-actor-records.md).
local aftermathLanding = { x = -205.201, y = 18.645, z = -680.202, rot = 2.266 }
-- The Sands exit door's street landing. Retail lands the report on a public Ul'dah street.
local uldahStreet = { x = -216.520, y = 190.000, z = 30.500, rot = 2.320 }

-- worldMaster row 51035 is a SHEET macro into xtx/npcLsBfrxtx: parameter 1 picks the row,
-- 2-6 pass through and 7 is the row's string parameter 6, the companion nickname.
local tataruPearlRow = 38
-- 0x0165 carries 52 parameter bytes: six int32 parameters, the string's tag and NUL and the end
-- tag leave 19 for the name.
local pearlNicknameLimit = 19

-- Raised by the field tick until the waiter plays MAN40625.
local ambushSignal = 'man406ImperialsCornered'

-- Holder chatter (man406 rows 240-251) and the Sands crowd order the client gives it.
local sandsCrowdChatter =
{
    [bahamut.enpcClass.TATARU] = 'processEvent000_1',
    [bahamut.enpcClass.SERANELIEN] = 'processEvent000_2',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent000_3',
    [bahamut.enpcClass.NENEKANI] = 'processEvent000_4',
    [bahamut.enpcClass.GODFREY] = 'processEvent000_5',
    [bahamut.enpcClass.FENANA] = 'processEvent000_6',
    [bahamut.enpcClass.NONORU] = 'processEvent000_7',
}

-- While the briefing runs Tataru says rows 370 and 371. The crowd repeats its holder lines (CALIBRATION).
local briefingChatter =
{
    [bahamut.enpcClass.TATARU] = 'processEvent010_8',
    [bahamut.enpcClass.SERANELIEN] = 'processEvent000_2',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent000_3',
    [bahamut.enpcClass.NENEKANI] = 'processEvent000_4',
    [bahamut.enpcClass.GODFREY] = 'processEvent000_5',
    [bahamut.enpcClass.FENANA] = 'processEvent000_6',
    [bahamut.enpcClass.NONORU] = 'processEvent000_7',
}

-- The lobby after man40615 (Tataru row 35 in four recordings). Journals 15 and 20 keep it (CALIBRATION).
-- Two client talks stay unwired: processEvent015_4 (Cenmin, rows 260 and 261) needs a public Cenmin spawn
-- the Sands lack, and no recording places processEvent015_5 (Minfilia's rows 33 and 34 without the pE16 tuple).
local lobbyChatter =
{
    [bahamut.enpcClass.TATARU] = 'pE17',
    [bahamut.enpcClass.SERANELIEN] = 'pE18',
    [bahamut.enpcClass.MINFILIA] = 'pE16',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent000_3',
}

-- At Prog 30, before the report, the Sands crowd speaks rows 271-281 (no recording).
local returnChatter =
{
    [bahamut.enpcClass.SERANELIEN] = 'pE61',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent060_2',
    [bahamut.enpcClass.NENEKANI] = 'processEvent060_3',
    [bahamut.enpcClass.GODFREY] = 'processEvent060_4',
    [bahamut.enpcClass.FENANA] = 'processEvent060_5',
    [bahamut.enpcClass.NONORU] = 'processEvent060_6',
}

-- Keyed by journal phase: Prog 0 is journal 1, Prog 5 0, Prog 10 5, Prog 15 10, Prog 20 15, Prog 25 20, Prog 30 25.
local chatterByPhase =
{
    [1] = sandsCrowdChatter,
    [0] = briefingChatter,
    [5] = briefingChatter,
    [10] = lobbyChatter,
    [15] = lobbyChatter,
    [20] = lobbyChatter,
    [25] = returnChatter,
}

-- pE16, pE17, pE18 and pE61 read the companion tuple (the client's man406 script, A3..A7).
local companionChatter = { pE16 = true, pE17 = true, pE18 = true, pE61 = true }

local sandsCrowd =
{
    bahamut.enpcClass.SERANELIEN,
    bahamut.enpcClass.SAHJA_ZHWAN,
    bahamut.enpcClass.NENEKANI,
    bahamut.enpcClass.GODFREY,
    bahamut.enpcClass.FENANA,
    bahamut.enpcClass.NONORU,
}

-- Hall talk routing by speaker: careworn says rows 252/253, dispassionate 254/255 and hardened
-- 256/257 (N_IasI6R004, x8IacxNOFKI).
local briefings =
{
    [bahamut.enpcClass.ALA_MHIGAN_RESISTANCE_CAPTAIN] = { flag = 'CaptainBriefed', eventName = 'processEvent010_1' },
    [bahamut.enpcClass.BRUTISH_RESISTANCE_MEMBER] = { flag = 'BrutishBriefed', eventName = 'processEvent010_2' },
    [bahamut.enpcClass.STRAPPING_RESISTANCE_MEMBER] = { flag = 'StrappingBriefed', eventName = 'processEvent010_3' },
    [bahamut.enpcClass.CAREWORN_REBEL_WARRIOR] = { flag = 'CarewornBriefed', eventName = 'processEvent010_4' },
    [bahamut.enpcClass.DISPASSIONATE_RESISTANCE_MEMBER] = { flag = 'DispassionateBriefed', eventName = 'processEvent010_5' },
    [bahamut.enpcClass.HARDENED_REBEL_WARRIOR] = { flag = 'HardenedBriefed', eventName = 'processEvent010_6' },
}

-- The children's optional, repeatable lines, rows 38-42 (Do1YA267ZOk 24:30-24:54).
local childLines =
{
    [bahamut.enpcClass.SHUDDERING_CHILD] = 'processEvent045_1',
    [bahamut.enpcClass.COWERING_CHILD] = 'processEvent045_2',
    [bahamut.enpcClass.SHIVERING_CHILD] = 'processEvent045_3',
    [bahamut.enpcClass.CRIED_OUT_CHILD] = 'processEvent045_4',
    [bahamut.enpcClass.TERRIFIED_CHILD] = 'processEvent045_5',
}

local isLevelMet = quest:levelGate()

local isInWakingSands = quest:inZone(bahamut.zone.MERCHANTS_WARD)
local isOutOfWakingSands = quest:outOfZone(bahamut.zone.MERCHANTS_WARD)

local function isInPublicSands(player)
    return player:getZoneId() == bahamut.zone.MERCHANTS_WARD and player:getPrivateArea() == nil
end

local function isInArea(player, name)
    local area = player:getPrivateArea()
    return area ~= nil and area.name == quest.contentAreas[name].content
end

local function isInHall(player)
    return isInArea(player, 'hall')
end

local function isInField(player)
    return isInArea(player, 'field')
end

local function isInCave(player)
    return isInArea(player, 'cave')
end

local function isOutOfContent(player)
    return player:getPrivateArea() == nil
end

-- The camp trigger spawns only in public zone 190. The duty's private copies share the zone id.
local function isAtRevenantsToll(player)
    return player:getZoneId() == bahamut.zone.MOR_DHONA and player:getPrivateArea() == nil
end

local function isHolderInSands(player)
    return isLevelMet(player) and isInWakingSands(player)
end

local function isHolderOutOfSands(player)
    return isLevelMet(player) and isOutOfWakingSands(player)
end

local function isFullyBriefed(activeQuest)
    for _, briefing in pairs(briefings) do
        if not quest:getFlag(activeQuest, briefing.flag) then
            return false
        end
    end

    return true
end

quest.phases =
{
    -- Prog 0, the holder. The door stays armed below level 46, where onPush walks the player into
    -- the solar as the door template does.
    [1] =
    {
        -- The engine-hook route answers only the classes a phase declares.
        enpcs = quest:appendEnpcs(
            {
                bahamut.enpcClass.TATARU,
                { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
            }, sandsCrowd, {}),

        markers =
        {
            { marker = bahamut.journalMarker.futuresPerfect.HALL,            when = isHolderInSands },
            { marker = bahamut.journalMarker.futuresPerfect.MARKET_ENTRANCE, when = isHolderOutOfSands },
        },
    },

    -- Prog 5: the briefing. The east door row routes the Hall's exit door and the public one alike.
    [0] =
    {
        enpcs = quest:appendEnpcs(
            {
                bahamut.enpcClass.TATARU,
                { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR,                icon = bahamut.questIcon.NONE, talk = false,                                       push = true },
                { enpc = bahamut.enpcClass.OFFICE_EAST_DOOR,                icon = bahamut.questIcon.NONE, talk = false,                                       push = true },
                -- Each Resistance member keeps a "!" until his first talk (Do1YA267ZOk 02:06-02:10, x8IacxNOFKI 00:55-02:08).
                { enpc = bahamut.enpcClass.ALA_MHIGAN_RESISTANCE_CAPTAIN,   icon = bahamut.questIcon.MAP,  when = quest:flagCheck(nil, 'CaptainBriefed') },
                { enpc = bahamut.enpcClass.BRUTISH_RESISTANCE_MEMBER,       icon = bahamut.questIcon.MAP,  when = quest:flagCheck(nil, 'BrutishBriefed') },
                { enpc = bahamut.enpcClass.STRAPPING_RESISTANCE_MEMBER,     icon = bahamut.questIcon.MAP,  when = quest:flagCheck(nil, 'StrappingBriefed') },
                { enpc = bahamut.enpcClass.CAREWORN_REBEL_WARRIOR,          icon = bahamut.questIcon.MAP,  when = quest:flagCheck(nil, 'CarewornBriefed') },
                { enpc = bahamut.enpcClass.DISPASSIONATE_RESISTANCE_MEMBER, icon = bahamut.questIcon.MAP,  when = quest:flagCheck(nil, 'DispassionateBriefed') },
                { enpc = bahamut.enpcClass.HARDENED_REBEL_WARRIOR,          icon = bahamut.questIcon.MAP,  when = quest:flagCheck(nil, 'HardenedBriefed') },
            }, sandsCrowd, {}),

        markers = { bahamut.journalMarker.futuresPerfect.HALL },
    },

    -- Prog 10: after man40610 only the captain keeps his "!" (x8IacxNOFKI 02:13-03:40).
    [5] =
    {
        enpcs = quest:appendEnpcs(
            {
                bahamut.enpcClass.TATARU,
                { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR,              icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.OFFICE_EAST_DOOR,              icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.ALA_MHIGAN_RESISTANCE_CAPTAIN, icon = bahamut.questIcon.MAP },
            }, sandsCrowd, {}),

        markers = { bahamut.journalMarker.futuresPerfect.HALL },
    },

    -- Prog 15: the lobby. HIDE draws the invisible camp trigger's "!" on the minimap.
    [10] =
    {
        enpcs =
        {
            bahamut.enpcClass.TATARU,
            bahamut.enpcClass.SERANELIEN,
            bahamut.enpcClass.MINFILIA,
            bahamut.enpcClass.SAHJA_ZHWAN,
            { enpc = bahamut.enpcClass.REVENANTS_TOLL_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = isAtRevenantsToll },
        },

        markers = { bahamut.journalMarker.futuresPerfect.REVENANTS_TOLL },
    },

    -- Prog 20: inside the duty, and after a failure or a relog, when the camp trigger relaunches it.
    [15] =
    {
        enpcs =
        {
            bahamut.enpcClass.TATARU,
            bahamut.enpcClass.SERANELIEN,
            bahamut.enpcClass.MINFILIA,
            bahamut.enpcClass.SAHJA_ZHWAN,
            { enpc = bahamut.enpcClass.REVENANTS_TOLL_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = isAtRevenantsToll },
        },

        markers =
        {
            { marker = bahamut.journalMarker.futuresPerfect.BATTLEFIELD,    when = isInField },
            { marker = bahamut.journalMarker.futuresPerfect.REVENANTS_TOLL, when = isOutOfContent },
        },
    },

    -- Prog 25: the cave, and the camp trigger that relaunches it after a disconnect.
    [20] =
    {
        enpcs =
        {
            bahamut.enpcClass.TATARU,
            bahamut.enpcClass.SERANELIEN,
            bahamut.enpcClass.MINFILIA,
            bahamut.enpcClass.SAHJA_ZHWAN,
            { enpc = bahamut.enpcClass.REVENANTS_TOLL_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = isAtRevenantsToll },
            { enpc = bahamut.enpcClass.ECHO_CAVE_EXIT_TRIGGER, icon = bahamut.questIcon.NONE, talk = false, push = isInCave },
        },

        markers =
        {
            { marker = bahamut.journalMarker.futuresPerfect.ECHO_CAVE,      when = isInCave },
            { marker = bahamut.journalMarker.futuresPerfect.REVENANTS_TOLL, when = isOutOfContent },
        },
    },

    -- Prog 30: the aftermath, then the report.
    [25] =
    {
        enpcs = quest:appendEnpcs(
            {
                { enpc = bahamut.enpcClass.TATARU, icon = bahamut.questIcon.PLATE },
            }, sandsCrowd, {}),

        markers =
        {
            { marker = bahamut.journalMarker.futuresPerfect.TATARU_REPORT,   when = isInWakingSands },
            { marker = bahamut.journalMarker.futuresPerfect.MARKET_ENTRANCE, when = isOutOfWakingSands },
        },
    },
}

local function delegateChatter(player, activeQuest, phase, classId)
    local chatter = chatterByPhase[phase]
    local eventName = chatter and chatter[classId]
    if eventName == nil then
        return
    end

    if companionChatter[eventName] then
        quest:delegateCompanion(player, activeQuest, eventName)
    else
        quest:delegate(player, activeQuest, eventName)
    end
end

-- Row 110019 renders its current objective only at journals 0, 5, 10, 15, 20 and 25
-- (xtx_quest.csv row 110019), so the holder sits at 1, where nothing renders.
local journalByProg = { [0] = 1, [5] = 0, [10] = 5, [15] = 10, [20] = 15, [25] = 20, [30] = 25, [31] = 25 }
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
            -- addQuest seeds phase 0, so this write prints one 25116, the Lord Errant holder's divergence.
            journal = { phase = journalByProg[0] },
            -- onStart runs on the resume of Of Men They Sing's after-warp notice.
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(activeQuest)
    end

    -- Tataru's pearl (xtx/npcLsBfrxtx row 38) arms once per grant. The accept ends it.
    activeQuest:newNpcLsMsg(bahamut.npcLinkshell.PATH_OF_THE_TWELVE)
end

-- Hand written rather than declared: the read quest.npcLsFlow synthesizes is
-- gated on linkshell 1, and the Path of the Twelve is its own linkshell row.
quest.onNpcLS = function(player, activeQuest, from, msgStep)
    if from == bahamut.npcLinkshell.PATH_OF_THE_TWELVE and quest:getProg(player) == 0 then
        local nickname = player:getSNpcNickname() or ''
        if nickname ~= '' and #nickname <= pearlNicknameLimit then
            -- 1 to 5 are the client's own defaults for the sheet row's unused parameters.
            player:sendGameMessageLocalizedDisplayName(getWorldMaster(), bahamut.gameMessage.NPC_LINKSHELL_BEFORE_QUEST,
                bahamut.messageType.NPC_LINKSHELL, bahamut.displayName.TATARU, tataruPearlRow, 1, 2, 3, 4, 5, nickname)
        end

        if msgStep <= 1 then
            activeQuest:readNpcLsMsg()
        end
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- Tataru's topic list carries the reselect topic below level 46, where the holder's
-- talk has no offer to point at, so the quest stays off her list until then.
quest.isTalkTopicOffered = function(player, activeQuest, npc)
    return npc:getActorClassId() ~= bahamut.enpcClass.TATARU or
        quest:getProg(player) ~= 0 or isLevelMet(player)
end

-- The journal rows read the initial town at position 3 ($E8(3), rows 231 and 232) and the nickname at 6 ($EA(6)).
quest.getJournalInformation = function(player, activeQuest)
    return 0, 0, player:getInitialTown(), 0, 0, player:getSNpcNickname()
end

local function walkIntoSolar(player)
    local solarY = player:getZoneId() == bahamut.zone.PEASANTS_WARD and peasantsWardSolarY or solar.y
    getWorldManager():warpToPosition(player, solar.x, solarY, solar.z, solar.rot)
end

-- pES returns the man40600 scene result on accept, and reading 1 or true as accept
-- follows Of Men They Sing. A decline lands in the solar as the door would.
local function acceptAtHallDoor(player, activeQuest)
    local answer = quest:delegateCompanion(player, activeQuest, 'pES')
    player:endEvent()
    if answer ~= 1 and answer ~= true then
        walkIntoSolar(player)
        return
    end

    if quest:advanceTo(player, 5, 'hall:accept') ~= 'applied' then
        return
    end

    local accepted = player:getQuest(quest.questId)
    if accepted ~= nil then
        accepted:endOfNpcLsMsgs()
    end

    -- pES fades in only after a warp, so the Hall warp releases man40600.
    quest:enterContent(player, 'hall', hallLanding)
end

-- The public west door is the Hall's entrance: the holder's push offers the quest, a push
-- during the briefing re-enters the Hall with its talk flags kept.
local function officeWestDoorOnPush(player, activeQuest, sequence)
    -- The door class asks the client's own move question before it moves anyone,
    -- and this route answers ahead of the door template, so the ask is replayed here.
    if not quest:askDoorMove(player) then
        return
    end

    if isInPublicSands(player) and sequence == 0 and isLevelMet(player) then
        acceptAtHallDoor(player, activeQuest)
        return
    elseif isInPublicSands(player) and (sequence == 5 or sequence == 10) then
        player:endEvent()
        quest:enterContent(player, 'hall', hallLanding)
        return
    end

    player:endEvent()
    walkIntoSolar(player)
end

-- Inside the Hall the east door leaves the briefing with the farewell's two lines, which retail prints in
-- either order (V06YaIOWyQw 03:27-03:32). Outside it the door walks to the office hall as the template does.
local function officeEastDoorOnPush(player)
    if not quest:askDoorMove(player) then
        return
    end

    player:endEvent()
    if isInHall(player) then
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE, bahamut.messageType.SYSTEM)
        player:getZone():contentFinished()
        getWorldManager():changeZone(player, nil, 0, 15, officeHall.x, officeHall.y, officeHall.z, officeHall.rot,
            bahamut.zone.MERCHANTS_WARD)
        return
    end

    getWorldManager():warpToPosition(player, officeHall.x, officeHall.y, officeHall.z, officeHall.rot)
end

-- Retail asks first (25015) and binds by hand before man40620. A retry skips the scene and the journal
-- line (Do1YA267ZOk 10:32-11:42, 15:22-15:38). Its ask is a CALIBRATION: D57ud5qfi4w 00:08 shows none.
local function campTriggerOnPush(player, activeQuest, sequence)
    if quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 then
        player:endEvent()
        return
    end

    if sequence == 25 then
        player:endEvent()
        quest:enterContent(player, 'cave', caveLanding)
        return
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE, bahamut.messageType.SYSTEM)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.BOUND_BY_DUTY, bahamut.messageType.SYSTEM)
    if not quest:getFlag(activeQuest, 'CampSceneSeen') then
        -- false selects man40620's after-warp fade, which the duty warp releases.
        quest:delegate(player, activeQuest, 'processEvent020', false)
        activeQuest = player:getQuest(quest.questId)
        if activeQuest == nil then
            player:endEvent()
            return
        end

        quest:setFlag(activeQuest, 'CampSceneSeen', true)
    end

    player:endEvent()
    if quest:getProg(player) == 15 and quest:advanceTo(player, 20, 'camp:duty') ~= 'applied' then
        return
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    quest:enterContent(player, 'field', fieldLanding)
end

-- Walking toward the cave mouth asks again (25015), then man40650 plays with no load
-- and fades in at the camp (Do1YA267ZOk 25:06-29:04).
local function caveExitOnPush(player, activeQuest)
    if quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 then
        player:endEvent()
        return
    end

    quest:delegateCompanion(player, activeQuest, 'pE50')
    player:endEvent()
    if quest:advanceTo(player, 30, 'cave:vision') ~= 'applied' then
        return
    end

    player:getZone():contentFinished()
    quest:enterContent(player, 'aftermath', aftermathLanding)
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()

    if classId == bahamut.enpcClass.OFFICE_WEST_DOOR then
        officeWestDoorOnPush(player, activeQuest, sequence)
        return
    elseif classId == bahamut.enpcClass.OFFICE_EAST_DOOR then
        officeEastDoorOnPush(player)
        return
    elseif classId == bahamut.enpcClass.REVENANTS_TOLL_TRIGGER and isAtRevenantsToll(player) and
        (sequence == 15 or sequence == 20 or sequence == 25) then
        campTriggerOnPush(player, activeQuest, sequence)
        return
    elseif classId == bahamut.enpcClass.ECHO_CAVE_EXIT_TRIGGER and sequence == 25 and isInCave(player) then
        caveExitOnPush(player, activeQuest)
        return
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

quest.onTalk = function(player, activeQuest, npc)
    local classId = npc:getActorClassId()

    if classId == bahamut.enpcClass.TATARU and quest:getProg(player) == 30 and
        not quest:getFlag(activeQuest, 'RewardSceneSeen') then
        -- man40660 fades in only after a warp, so the report rides the after-warp
        -- director out to Ul'dah and quest.onNotice pays as it lands. The client keeps A4 raw here.
        quest:companionReport(player, activeQuest, 'pE60', uldahStreet)
        return
    end

    delegateChatter(player, activeQuest, activeQuest:getPhase(), classId)
    player:endEvent()
    activeQuest:updateENpcs()
end

-- Every park can outlive its handle, so each waiter step resolves the quest
-- again and stops unless the field duty is still the live phase.
local function refreshFieldQuest(player)
    return quest:getActiveAt(player, 20)
end

-- A repeated raise held behind the scene finds the flag set and plays nothing.
local function playAmbush(player, actor)
    local activeQuest = refreshFieldQuest(player)
    if activeQuest == nil or quest:getFlag(activeQuest, 'AmbushSeen') then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    activeQuest = refreshFieldQuest(player)
    if activeQuest == nil then
        return
    end

    quest:delegate(player, activeQuest, 'processEvent025')
    activeQuest = refreshFieldQuest(player)
    if activeQuest ~= nil then
        quest:setFlag(activeQuest, 'AmbushSeen', true)
    end

    player:endEvent()
end

-- pE30 plays man40630, man40635 and man40645, then fades in only after a warp, so the
-- cave warp releases it (D57ud5qfi4w 04:55-09:00).
local function finishField(player, actor)
    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    local activeQuest = refreshFieldQuest(player)
    if activeQuest == nil then
        return
    end

    quest:delegateCompanion(player, activeQuest, 'pE30')
    activeQuest = refreshFieldQuest(player)
    if activeQuest == nil then
        return
    end

    local result = quest:transition(player,
        {
            milestone = 'field:won',
            prog = { from = 20, to = 25 },
            journal = { phase = journalByProg[25] },
            cause = 'coroutineComplete',
        })
    if result ~= 'applied' then
        return
    end

    -- Inside a content group the zone-in derive is skipped, so refresh here.
    activeQuest:updateENpcs()
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    quest:enterContent(player, 'cave', caveLanding)
end

-- The content director's notice arms the loading veil, and questBaseRewardSeting lifts it.
-- The Hall, the cave and the aftermath only derive their rows. The field parks as the duty waiter.
quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.FUTURES_PERFECT)
    if activeQuest == nil then
        return
    end

    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()

    activeQuest = refreshFieldQuest(player)
    if activeQuest == nil or not isInField(player) then
        activeQuest = player:getQuest(bahamut.quest.mainScenario.FUTURES_PERFECT)
        if activeQuest ~= nil then
            -- The content group skips the zone-in derive, so the rows are derived here.
            activeQuest:updateENpcs()
        end

        return
    end

    activeQuest:updateENpcs()

    -- A parked waiter cannot advance the Prog, so the content tick owns the duty stage and
    -- this loop only plays the ambush on its raise and finishes on the win.
    while true do
        local fired = waitForSignalOr(ambushSignal, bahamut.instance.outcomes.SimpleContentMan40602.winSignal)
        if refreshFieldQuest(player) == nil then
            return
        end

        if fired == ambushSignal then
            playAmbush(player, actor)
        else
            finishField(player, actor)
            return
        end
    end
end

-- sqrwa goes before the completion, which clears the handle a queued
-- delegate carries. Neither caller runs under a recorded completion.
local function payReward(player, activeQuest)
    -- The linkshell outlives the quest row, so an unread call must end before the completion.
    activeQuest:endOfNpcLsMsgs()
    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    local result = quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = 30, to = 31 },
            journal = { phase = journalByProg[31] },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        -- The last playable main scenario quest: nothing is granted after it.
        player:completeQuest(bahamut.quest.mainScenario.FUTURES_PERFECT)
    end
end

quest.afterWarpDirector = 'AfterQuestWarpDirector'

quest.onNotice = function(player, activeQuest, target)
    if quest:getProg(player) == 30 and quest:getFlag(activeQuest, 'RewardSceneSeen') then
        dismissNowLoadingVeil(player, activeQuest)
        -- The veil lift can park the coroutine, so resolve the quest again.
        activeQuest = player:getQuest(bahamut.quest.mainScenario.FUTURES_PERFECT)
        if activeQuest ~= nil then
            payReward(player, activeQuest)
        end
    end

    player:endEvent()
end

-- man40615 fades in only after a warp, so the exit to the lobby by the Hall door releases it.
local function captainFarewellOnTrigger(player, activeQuest)
    quest:delegateCompanion(player, activeQuest, 'pE15')
    player:endEvent()
    if quest:advanceTo(player, 15, 'hall:farewell') ~= 'applied' then
        return
    end

    -- Retail prints both lines on the way out, in either order (x8IacxNOFKI 05:28-05:35, Do1YA267ZOk 08:06-08:10).
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE, bahamut.messageType.SYSTEM)
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, officeHall.x, officeHall.y, officeHall.z, officeHall.rot,
        bahamut.zone.MERCHANTS_WARD)
end

-- The sixth distinct talk closes into man40610 in the same event (x8IacxNOFKI 01:30-01:40).
local function brieferOnTrigger(player, npc, activeQuest)
    local classId = npc:getActorClassId()
    if classId == bahamut.enpcClass.ALA_MHIGAN_RESISTANCE_CAPTAIN and quest:getProg(player) == 10 then
        captainFarewellOnTrigger(player, activeQuest)
        return
    end

    local briefing = briefings[classId]
    if briefing == nil then
        player:endEvent()
        return
    end

    quest:delegate(player, activeQuest, briefing.eventName)
    activeQuest = player:getQuest(quest.questId)
    if activeQuest == nil then
        player:endEvent()
        return
    end

    quest:setFlag(activeQuest, briefing.flag, true)
    if quest:getProg(player) == 5 and isFullyBriefed(activeQuest) then
        quest:delegateCompanion(player, activeQuest, 'pE10')
        player:endEvent()
        quest:advanceTo(player, 10, 'hall:briefed')
        return
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- Minfilia says row 356 before man40610 and row 357 after it, a CALIBRATION from the method order.
local function hallMinfiliaOnTrigger(player, npc, activeQuest)
    quest:delegate(player, activeQuest, quest:getProg(player) == 5 and 'processEvent010_7' or 'processEvent010_9')
    player:endEvent()
end

local function hallCompanionOnTrigger(player, npc, activeQuest)
    quest:delegateCompanion(player, activeQuest, 'pE01')
    player:endEvent()
end

local function childOnTrigger(player, npc, activeQuest)
    local eventName = childLines[npc:getActorClassId()]
    if eventName ~= nil then
        quest:delegate(player, activeQuest, eventName)
    end

    player:endEvent()
end

local function aftermathCompanionOnTrigger(player, npc, activeQuest)
    quest:delegateCompanion(player, activeQuest, 'pE52')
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
    -- The Hall briefing: the content roster, keyed by the unique ids the Hall spawns.
    {
        check = function(player, prog)
            return prog == 5 or prog == 10
        end,

        [bahamut.zone.MERCHANTS_WARD] =
        {
            ['Man406_Resistance_Leader'] = { onTrigger = brieferOnTrigger },
            ['Man406_Resistance_Hf'] = { onTrigger = brieferOnTrigger },
            ['Man406_Resistance_Rd'] = { onTrigger = brieferOnTrigger },
            ['Man406_Resistance_Rrm'] = { onTrigger = brieferOnTrigger },
            ['Man406_Resistance_Bb'] = { onTrigger = brieferOnTrigger },
            ['Man406_Resistance_Hf2'] = { onTrigger = brieferOnTrigger },
            ['Man406_Hall_Minfilia'] = { onTrigger = hallMinfiliaOnTrigger },
            ['Path_Companion'] = { onTrigger = hallCompanionOnTrigger },
        },
    },

    -- The cave: the five children, optional and repeatable.
    {
        check = function(player, prog)
            return prog == 25
        end,

        [bahamut.zone.MOR_DHONA] =
        {
            ['Man406_Shuddering_Child'] = { onTrigger = childOnTrigger },
            ['Man406_Cowering_Child'] = { onTrigger = childOnTrigger },
            ['Man406_Shivering_Child'] = { onTrigger = childOnTrigger },
            ['Man406_Cried_Out_Child'] = { onTrigger = childOnTrigger },
            ['Man406_Terrified_Child'] = { onTrigger = childOnTrigger },
        },
    },

    -- The camp aftermath: the companion's repeatable pE52.
    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.MOR_DHONA] =
        {
            ['Path_Companion'] = { onTrigger = aftermathCompanionOnTrigger },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog, activeQuest)
            return prog == 30 and quest:getFlag(activeQuest, 'RewardSceneSeen')
        end,

        [bahamut.zone.MERCHANTS_WARD] =
        {
            ['Tataru'] = { onTrigger = tataruFallbackOnTrigger },
        },
    },
}

return quest
