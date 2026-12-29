-----------------------------------
-- It Kills with Fire
-- The Grand Company quest all three companies share (111416, 111616, 111816):
-- the client loads /Quest/Scenario/Gcl/Gcl101 for each id, so one builder
-- serves the three quest files. Also owns the Bowl of Embers raid entry
-- through Louisoix and the raid exit the Ifrit encounter calls.
-----------------------------------

require('globals/instance_raid')

bahamut = bahamut or {}
bahamut.itKillsWithFire = bahamut.itKillsWithFire or {}

local itKillsWithFire = bahamut.itKillsWithFire
local raid = bahamut.instanceRaid

-- xtx/raidDungeon row 4, the Bowl of Embers (InstanceRaidLesserIfrit).
itKillsWithFire.contentId = 4

-- The quest journal: parties of up to four DoW/DoM at level 25, 30 minutes.
itKillsWithFire.minLevel = 25
itKillsWithFire.maxPartySize = 4
itKillsWithFire.limitSeconds = 30 * 60

-- The Hard arena entry (enter_ifrit.xiv 0x00CE, both players).
itKillsWithFire.entry = { x = 2508.8, y = 247.0, z = 2211.2, rot = 1.56, spawnType = 0x10 }

-- Beside Louisoix at Apkallus Falls; spawn type 2 as the Hard exit warp sends it
-- (ifrit_fight.xiv). The position is a calibration.
itKillsWithFire.exit = { x = 19.5, y = 22.2, z = -1557.5, rot = 2.4, zoneId = bahamut.zone.GRIDANIA_206, spawnType = 2 }

-- Entry and exit music and weather as the Hard entry sends them (enter_ifrit.xiv):
-- track 7 on arrival, battle track 23 before the opening scene ends, weather PRIMAL.
local entryMusic = bahamut.musicSong.STREAMLESS_7
local battleMusic = bahamut.musicSong.PRIMAL_JUDGMENT

-- The raid director's notice event as instance_raid plays it. Sum6a0 owns
-- sum6a000; a member without the quest plays it from its static actor.
local notice =
{
    cutscene = 'sum6a000',
    cutsceneQuest = 110627,
    contentId = itKillsWithFire.contentId,
    limitSeconds = itKillsWithFire.limitSeconds,
    music = entryMusic,
    battleMusic = battleMusic,
    exit = itKillsWithFire.exit,
}

-- A wipe or the time limit plays the raid's failedEvent before the exit warp:
-- the client shows the reason's line, fades, then ends the event. Retail warped
-- 11 s after the wipe, 9 s of it the fade [RCAP ifrit_fight 9507-9617].
itKillsWithFire.failSignal = 'itKillsWithFireIfritFailed'
-- Reason of the failure the raid event is about to show, by owner actor id.
itKillsWithFire.pendingFailures = {}

-- The party stays in the arena this long after Ifrit falls, before the closing
-- scene and the exit. No retail capture shows a clear [DESIGN].
local clearHoldSeconds = 3

-- A party member of rank Private Third Class or above has enlisted (quest sheet
-- column 53: rank 11); Recruit (127) has not.
local enlistedRank = 11
local recruitRank = 127

local companyIds =
{
    bahamut.quest.grandCompany.maelstrom.IT_KILLS_WITH_FIRE_LIMSA_LOMINSA,
    bahamut.quest.grandCompany.twinAdder.IT_KILLS_WITH_FIRE_GRIDANIA,
    bahamut.quest.grandCompany.immortalFlames.IT_KILLS_WITH_FIRE_ULDAH,
}

-- Per company: the officer who offers and takes the quest, its client
-- functions, the two quests before enlistment, and the rank field.
local companies =
{
    [bahamut.quest.grandCompany.maelstrom.IT_KILLS_WITH_FIRE_LIMSA_LOMINSA] =
    {
        company = bahamut.grandCompany.MAELSTROM,
        zoneId = bahamut.zone.MAELSTROM_COMMAND,
        officer = 'Storm_Guincum',
        officerClass = bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM,
        officerMarker = bahamut.journalMarker.itKillsWithFireLimsaLominsa.GUINCUM,
        offerEvent = 'processEventGuincumStart',
        turnInEvent = 'processEvent_080_L',
        rankField = 'gcRankLimsa',
        before =
        {
            bahamut.quest.grandCompany.maelstrom.THE_PRICE_OF_INTEGRITY,
            bahamut.quest.grandCompany.maelstrom.TESTING_THE_WATERS,
        },
    },
    [bahamut.quest.grandCompany.twinAdder.IT_KILLS_WITH_FIRE_GRIDANIA] =
    {
        company = bahamut.grandCompany.TWIN_ADDER,
        zoneId = bahamut.zone.ADDERS_NEST,
        officer = 'Serpent_Fulke',
        officerClass = bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE,
        officerMarker = bahamut.journalMarker.itKillsWithFireLimsaLominsa.FULKE,
        offerEvent = 'processEventFulkeStart',
        turnInEvent = 'processEvent_080_G',
        rankField = 'gcRankGridania',
        before =
        {
            bahamut.quest.grandCompany.twinAdder.BREAKING_THE_SEALS,
            bahamut.quest.grandCompany.twinAdder.WHY_DID_IT_HAVE_TO_BE_SNAKES,
        },
    },
    [bahamut.quest.grandCompany.immortalFlames.IT_KILLS_WITH_FIRE_ULDAH] =
    {
        company = bahamut.grandCompany.IMMORTAL_FLAMES,
        zoneId = bahamut.zone.HALL_OF_FLAMES,
        officer = 'Flame_Aubrey',
        officerClass = bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
        officerMarker = bahamut.journalMarker.itKillsWithFireLimsaLominsa.AUBREY,
        offerEvent = 'processEventAubreyStart',
        turnInEvent = 'processEvent_080_U',
        rankField = 'gcRankUldah',
        before =
        {
            bahamut.quest.grandCompany.immortalFlames.CAREER_OPPORTUNITIES,
            bahamut.quest.grandCompany.immortalFlames.KINDLING_A_FLAME,
        },
    },
}

-- The six beasts in journal order (int2..int6, then str7 "a"), each with its flag.
local beasts =
{
    { bnpcClass = bahamut.bnpcClass.BAROMETZ,       flag = 'WindCrystal' },
    { bnpcClass = bahamut.bnpcClass.SLIPPERY_SYKES, flag = 'WaterCrystal' },
    { bnpcClass = bahamut.bnpcClass.NEST_COMMANDER, flag = 'EarthCrystal' },
    { bnpcClass = bahamut.bnpcClass.PYRAUSTA,       flag = 'LightningCrystal' },
    { bnpcClass = bahamut.bnpcClass.QUEEN_BOLETE,   flag = 'IceCrystal' },
    { bnpcClass = bahamut.bnpcClass.JACKANAPES,     flag = 'FireCrystal' },
}

-- What bahamut.gmCommands.prepareIfritRaid reads to set a player up: the three
-- quest ids, each version's company, rank field and earlier quests, the flag of
-- each crystal, and the enlisted and recruit ranks.
itKillsWithFire.setup =
{
    questIds = companyIds,
    companies = companies,
    crystalFlags = {},
    enlistedRank = enlistedRank,
    recruitRank = recruitRank,
}

for _, beast in ipairs(beasts) do
    table.insert(itKillsWithFire.setup.crystalFlags, beast.flag)
end

-- The player's own version of the quest and its definition, or nil.
itKillsWithFire.getHeldQuest = function(player)
    for _, questId in ipairs(companyIds) do
        local activeQuest = player:getQuest(questId)
        if activeQuest ~= nil then
            return Quest.getByQuestId(questId), activeQuest
        end
    end

    return nil
end

-- One exit for every end of the raid. The quest calls it after a clear, the
-- encounter after a wipe, the time limit or an abort; a failure leaves the
-- quest at the raid step. player is the content owner: party members return
-- natively when the area finishes.
itKillsWithFire.exitRaid = function(area, reason, player, textShown)
    raid.leave(notice, area, reason, player, textShown)
    if player == nil then
        bahamut.log.warn('itKillsWithFire.exitRaid: no owner passed; the area finished without the exit warp')
    end
end

-- The encounter's side of the raid (bahamut.ifrit.newContent).
itKillsWithFire.outcome =
{
    winSignal = function(owner)
        return bahamut.instance.outcomes.SimpleContentGcLesserIfrit.winSignal
    end,

    signalFailure = function(owner, reason)
        itKillsWithFire.pendingFailures[owner:getID()] = reason
        sendSignal(itKillsWithFire.failSignal)
    end,

    pendingFailure = function(owner)
        return itKillsWithFire.pendingFailures[owner:getID()]
    end,

    clearFailure = function(owner)
        itKillsWithFire.pendingFailures[owner:getID()] = nil
    end,

    exit = function(area, reason, owner)
        itKillsWithFire.exitRaid(area, reason, owner)
    end,
}

-- The opening and the clear run on the raid director. All three quests
-- register it, so the handler acts for whichever version the player holds.
-- The quest route keeps its own outcome: the encounter's global signals, no
-- recorded raid clear, and the quest's closing scene and advance.
local function raidNoticeOnEvent(player, director, eventName)
    local quest, activeQuest = itKillsWithFire.getHeldQuest(player)
    if not director.isPartyParticipant and
        (quest == nil or eventName ~= 'raidPlayerNoticeEvent' or quest:getProg(player) ~= 5) then
        player:endEvent()
        return
    end

    -- The opening resolves the scene's owner; the closing scene plays for the same one.
    local cutsceneOwner
    local winSignal = bahamut.instance.outcomes.SimpleContentGcLesserIfrit.winSignal
    raid.runNotice(nil, player, director, eventName, activeQuest, nil,
        {
            def = notice,
            signals = { clear = winSignal, fail = itKillsWithFire.failSignal },
            pendingFailures = itKillsWithFire.pendingFailures,
            -- startEvent(cutscene, owner, flag, contentID, start, finish, eventType, x, owner):
            -- InstanceRaidLesserIfrit.processStartEvent plays GC010105 when x is set,
            -- then sum6a000 plays, the cutReplay order for this quest.
            startArgs = function(owner)
                cutsceneOwner = owner
                return 1, owner
            end,
            record = false,
            holdSeconds = clearHoldSeconds,
            announce = true,
            stale = function()
                return not bahamut.quest.isSameRun(quest, player, activeQuest, 5)
            end,
            -- The scene plays before clearEvent: clearEvent orders the raid's leaving
            -- desktop, which keeps the HUD up over a later scene.
            onClear = function(clearedPlayer)
                callClientFunction(clearedPlayer, 'executeCutScene', 'gc010110', cutsceneOwner, true)
            end,
            afterClear = function(clearedPlayer)
                if quest ~= nil and activeQuest ~= nil and quest:getProg(clearedPlayer) == 5 then
                    quest:advanceTo(clearedPlayer, 6, 'raid:cleared')
                end
            end,
        })
end

-- Builds one company's version of the quest. Phases are the client's
-- sequence numbers (journal int1): Prog equals the phase, 8 is completion.
itKillsWithFire.new = function(questId)
    local row = companies[questId]
    assert(row ~= nil, string.format('itKillsWithFire.new: quest %s is not an It Kills with Fire version', tostring(questId)))

    local quest = Quest:new(questId)

    quest.flags =
    {
        WindCrystal = 0,
        WaterCrystal = 1,
        EarthCrystal = 2,
        LightningCrystal = 3,
        IceCrystal = 4,
        FireCrystal = 5,
        InfernoFlambeau = 6,
        BonusParty = 7,
    }

    quest.settlement = 'native'

    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv
    -- (3040 for 111416, 111616 and 111816). Seals from the client's quest_new_reward
    -- slot 5: 1000 at tier 1, 1500 at tier 2 (the company party).
    quest.rewards =
    {
        ['completion:event'] = { exp = 3040, seal_company = row.company, seal_amount = 1000 },
        ['completion:bonus'] = { exp = 3040, seal_company = row.company, seal_amount = 1500 },
    }

    quest.canAcceptQuest = function(player)
        local rank = player[row.rankField] or 0
        return quest:isUntaken(player) and
            quest:meetsLevelRequirement(player) and
            player:hasCompletedQuest(row.before[1]) and
            player:hasCompletedQuest(row.before[2]) and
            player.gcCurrent == row.company and
            rank >= enlistedRank and rank ~= recruitRank
    end

    quest.canCompleteQuest = function(player)
        return quest:getProg(player) == 8
    end

    quest.contentAreas =
    {
        ifrit =
        {
            path = '/Area/PrivateArea/Occupancy/RaidDungeonSimple',
            actor = 'The_Bowl_of_Embers/It_Kills_with_Fire',
            content = 'SimpleContentGcLesserIfrit',
            director = 'InstanceRaid/InstanceRaidLesserIfrit',
            contentZoneId = bahamut.zone.THE_BOWL_OF_EMBERS,
            maxPartySize = itKillsWithFire.maxPartySize,
        },
    }

    local markers = bahamut.journalMarker.itKillsWithFireLimsaLominsa
    local function newLouisoixPhase()
        return
        {
            enpcs =
            {
                { enpc = bahamut.enpcClass.LOUISOIX, icon = bahamut.questIcon.MAP },
                row.officerClass,
            },

            markers = { markers.LOUISOIX },
        }
    end

    quest.phases =
    {
        [0] = newLouisoixPhase(),
        [1] =
        {
            enpcs = { bahamut.enpcClass.LOUISOIX, row.officerClass },
            markers =
            {
                markers.BAROMETZ,
                markers.SLIPPERY_SYKES,
                markers.NEST_COMMANDER,
                markers.PYRAUSTA,
                markers.QUEEN_BOLETE,
                markers.JACKANAPES,
            },
        },
        [2] = newLouisoixPhase(),
        [3] =
        {
            enpcs = { bahamut.enpcClass.LOUISOIX, row.officerClass },
            markers = { markers.VOIDTONGUE_AHZABB_CHAH },
        },
        [4] = newLouisoixPhase(),
        [5] = newLouisoixPhase(),
        [6] = newLouisoixPhase(),
        [7] =
        {
            enpcs =
            {
                { enpc = row.officerClass, icon = bahamut.questIcon.PLATE },
                bahamut.enpcClass.LOUISOIX,
            },

            markers = { row.officerMarker },
        },
        [8] = {},
    }

    local function hasAllCrystals(activeQuest, justSet)
        for _, beast in ipairs(beasts) do
            if beast.flag ~= justSet and not quest:getFlag(activeQuest, beast.flag) then
                return false
            end
        end

        return true
    end

    -- A kill hook opens no event, so its transition is immediate.
    local function advanceOnKill(player, to, milestone)
        local result = quest:transition(player,
            {
                milestone = milestone,
                prog = { from = quest:getProg(player), to = to },
                journal = { phase = to },
                cause = 'immediate',
            })
        if result == 'applied' then
            bahamut.quest.refreshENpcs(player:getQuest(questId))
        end

        return result
    end

    -- Kills count for the player who lands them; the six beasts in any order,
    -- then the Voidtongue for the Inferno Flambeau.
    quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
        local prog = quest:getProg(player)
        if prog == 1 then
            for _, beast in ipairs(beasts) do
                if beast.bnpcClass == bnpcClassId and not quest:getFlag(activeQuest, beast.flag) then
                    quest:setFlag(activeQuest, beast.flag, true)
                    if hasAllCrystals(activeQuest, beast.flag) then
                        return advanceOnKill(player, 2, 'crystals:gathered')
                    end

                    return
                end
            end
        elseif prog == 3 and bnpcClassId == bahamut.bnpcClass.VOIDTONGUE_AHZABB_CHAH then
            quest:setFlag(activeQuest, 'InfernoFlambeau', true)
            return advanceOnKill(player, 4, 'flambeau:taken')
        end
    end

    -- int2..int6 hold the five crystals. The 7th parameter is a string: "a" fire
    -- crystal, "b" the Harmonizing Crystal, "c" the Harmonizing Crystal and the
    -- Inferno Flambeau.
    quest.getJournalInformation = function(player, activeQuest)
        local prog = quest:getProg(player)
        local gathering = prog == 1 or prog == 2
        local values = {}
        for i = 1, 5 do
            values[i] = (gathering and quest:getFlag(activeQuest, beasts[i].flag)) and 1 or 0
        end

        local held = ''
        if gathering and quest:getFlag(activeQuest, 'FireCrystal') then
            held = 'a'
        elseif prog == 3 then
            held = 'b'
        elseif prog == 4 or prog == 5 then
            held = 'c'
        end

        return values[1], values[2], values[3], values[4], values[5], held
    end

    quest.onEventStarted = raidNoticeOnEvent

    local function officerOfferOnTrigger(player, npc)
        return quest:sequence(
            quest:event(row.offerEvent):actor(getStaticActorById(bahamut.actorId.QUEST_MASK + questId)):expect(1),
            quest:lambda(function(acceptingPlayer)
                acceptingPlayer:addQuest(questId)
                if acceptingPlayer:getQuest(questId) == nil then
                    return true
                end

                quest:advanceTo(acceptingPlayer, 0, 'quest:start')
                return true
            end))
    end

    -- Each Louisoix step acts only for the run and progress that opened its scene.
    local function louisoixStep(player, activeQuest, to, milestone, ...)
        local progFrom = quest:getProg(player)
        quest:delegate(player, activeQuest, ...)
        player:endEvent()
        if bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
            quest:advanceTo(player, to, milestone)
        end
    end

    -- Lines 39 and 42 name the player's Scion contact by initial town.
    local function louisoixReceptacleOnTrigger(player, npc, activeQuest)
        louisoixStep(player, activeQuest, 1, 'receptacle:given', 'processEvent_010', player:getInitialTown())
    end

    local function louisoixCrystalsOnTrigger(player, npc, activeQuest)
        louisoixStep(player, activeQuest, 3, 'crystals:merged', 'processEvent_030')
    end

    -- The briefing parts have no talk turn of their own; _050_6 closes it.
    local function louisoixBriefingOnTrigger(player, npc, activeQuest)
        local progFrom = quest:getProg(player)
        for _, part in ipairs(
            { 'processEvent_050', 'processEvent_050_1', 'processEvent_050_2',
                'processEvent_050_3', 'processEvent_050_6',
            }) do
            quest:delegate(player, activeQuest, part)
            if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
                player:endEvent()
                return
            end
        end

        player:endEvent()
        quest:advanceTo(player, 5, 'raid:briefed')
    end

    -- a3 picks the company lines, a4 the level lines (94 and 95 at 45 or above).
    local function louisoixAftermathOnTrigger(player, npc, activeQuest)
        louisoixStep(player, activeQuest, 7, 'louisoix:reported', 'processEvent_070', row.company, player:getLevel())
    end

    -- The gate runs before the prompt so a refusal costs no answer. The native
    -- party check covers range, class, life, zone, event and mount for every
    -- member; level and quest are checked for the speaker only.
    local function getRaidRefusal(player)
        local entrants, refusal = quest:getContentEntrants(player, 'ifrit')
        if entrants == nil then
            return nil, refusal == 'partyTooLarge' and raid.text.PARTY_REQUIREMENTS or raid.text.REQUIREMENTS
        end

        if player:getLevel() < itKillsWithFire.minLevel or
            not (player:isDiscipleOfWar() or player:isDiscipleOfMagic()) then
            return nil, raid.text.PARTY_REQUIREMENTS
        end

        return entrants
    end

    local function louisoixRaidOnTrigger(player, npc, activeQuest)
        local entrants, refusalText = getRaidRefusal(player)
        if entrants == nil then
            quest:delegate(player, activeQuest, 'processEvent_060_NG')
            if refusalText == raid.text.PARTY_REQUIREMENTS then
                player:sendGameMessage(getWorldMaster(), refusalText, bahamut.messageType.SYSTEM,
                    itKillsWithFire.contentId, itKillsWithFire.minLevel, itKillsWithFire.maxPartySize)
            else
                player:sendGameMessage(getWorldMaster(), refusalText, bahamut.messageType.SYSTEM, itKillsWithFire.contentId)
            end

            player:endEvent()
            return
        end

        local progFrom = quest:getProg(player)
        local answer = callClientFunction(player, 'askEnterInstanceRaid', itKillsWithFire.contentId)
        if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
            player:endEvent()
            return
        end

        if answer ~= true and answer ~= 1 then
            quest:delegate(player, activeQuest, 'processEvent_060')
            player:endEvent()
            return
        end

        player:endEvent()
        quest.enterRaid(player, activeQuest, entrants)
    end

    -- Creates the Bowl of Embers for the player and the entrants and moves the
    -- player in. Returns false when the area could not be created.
    quest.enterRaid = function(player, activeQuest, entrants)
        -- Tier 2 of the reward: every entrant enlisted in the speaker's company
        -- (journal: "fully enlisted" members of the company).
        quest:setFlag(activeQuest, 'BonusParty',
            bahamut.grandCompany.partyMatches(player, row.company, itKillsWithFire.maxPartySize))

        local contentArea = quest:createContentArea(player, 'ifrit', entrants)
        if contentArea == nil then
            return false
        end

        raid.arrive(player, contentArea, itKillsWithFire.contentId, itKillsWithFire.entry)
        return true
    end

    -- a3 = 1 says the bonus lines (an all-company party), then sqrwa shows tier 2.
    local function officerTurnInOnTrigger(player, npc, activeQuest)
        local owned = player:getQuest(questId)
        local progFrom = quest:getProg(player)
        local bonus = quest:getFlag(activeQuest, 'BonusParty')
        quest:delegate(player, activeQuest, row.turnInEvent, bonus and 1 or 0)
        quest:transition(player,
            {
                milestone = bonus and 'completion:bonus' or 'completion:event',
                prog = { from = progFrom, to = 8 },
                journal = { phase = 8 },
                cause = 'coroutineComplete',
                complete = true,
            }, owned)
        player:endEvent()
    end

    local function isProg(value)
        return function(player, prog)
            return prog == value
        end
    end

    -- A held storyline quest's officer section outranks It Kills with Fire's.
    local function louisoixSection(prog, hooks)
        return
        {
            priority = bahamut.questPriority.OFFER,
            check = isProg(prog),

            [row.zoneId] =
            {
                [row.officer] = quest:progressEvent('processEvent_000', row.company),
            },

            [bahamut.zone.GRIDANIA_206] =
            {
                ['Louisoix'] = hooks,
            },
        }
    end

    quest.offers =
    {
        {
            [row.zoneId] =
            {
                [row.officer] =
                {
                    onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                    onTrigger = officerOfferOnTrigger,
                },
            },
        },
    }

    quest.sections =
    {
        louisoixSection(0, { onTrigger = louisoixReceptacleOnTrigger }),
        louisoixSection(1, quest:progressEvent('processEvent_010_1')),
        louisoixSection(2, { onTrigger = louisoixCrystalsOnTrigger }),
        louisoixSection(3, quest:progressEvent('processEvent_030_1')),
        louisoixSection(4, { onTrigger = louisoixBriefingOnTrigger }),
        louisoixSection(5, { onTrigger = louisoixRaidOnTrigger }),
        louisoixSection(6, { onTrigger = louisoixAftermathOnTrigger }),
        {
            priority = bahamut.questPriority.OFFER,
            check = isProg(7),

            [row.zoneId] =
            {
                [row.officer] =
                {
                    onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                    onTrigger = officerTurnInOnTrigger,
                },
            },

            [bahamut.zone.GRIDANIA_206] =
            {
                ['Louisoix'] = quest:progressEvent('processEvent_070_1'),
            },
        },
    }

    return quest
end

return itKillsWithFire
