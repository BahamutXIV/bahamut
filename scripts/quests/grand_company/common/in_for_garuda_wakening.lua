-----------------------------------
-- In for Garuda Wakening
-- The Grand Company quest all three companies share (111430, 111630, 111830):
-- the client loads /Quest/Scenario/Gcl/Gcl104 for each id, so one builder
-- serves the three quest files. Owns the Howling Eye (Normal) raid entry at
-- the Ixali beastman aetheryte.
-----------------------------------

bahamut = bahamut or {}
bahamut.inForGarudaWakening = bahamut.inForGarudaWakening or {}

local inForGarudaWakening = bahamut.inForGarudaWakening

local raidKey = 'garuda_normal'

-- Garuda falls, then the client's In for Garuda Wakening scene for the clear plays at the exit.
local clearCutscene = 'gc010420'

-- Each company's version: the officer who takes the report and the client
-- functions for it. Retail's prerequisites, the Gcl102 and Gcl103 chains, are
-- not scripted; It Kills with Fire stands in for them [DESIGN].
local companies =
{
    [bahamut.quest.grandCompany.maelstrom.IN_FOR_GARUDA_WAKENING_LIMSA_LOMINSA] =
    {
        company = bahamut.grandCompany.MAELSTROM,
        zoneId = bahamut.zone.MAELSTROM_COMMAND,
        officer = 'Storm_Guincum',
        officerClass = bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM,
        officerTalk = 'processEventGuincum01',
        turnInEvent = 'processEventGuincum03',
        rankField = 'gcRankLimsa',
        before = bahamut.quest.grandCompany.maelstrom.IT_KILLS_WITH_FIRE_LIMSA_LOMINSA,
    },
    [bahamut.quest.grandCompany.twinAdder.IN_FOR_GARUDA_WAKENING_GRIDANIA] =
    {
        company = bahamut.grandCompany.TWIN_ADDER,
        zoneId = bahamut.zone.ADDERS_NEST,
        officer = 'Serpent_Fulke',
        officerClass = bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE,
        officerTalk = 'processEventFulke01',
        turnInEvent = 'processEventFulke03',
        rankField = 'gcRankGridania',
        before = bahamut.quest.grandCompany.twinAdder.IT_KILLS_WITH_FIRE_GRIDANIA,
    },
    [bahamut.quest.grandCompany.immortalFlames.IN_FOR_GARUDA_WAKENING_ULDAH] =
    {
        company = bahamut.grandCompany.IMMORTAL_FLAMES,
        zoneId = bahamut.zone.HALL_OF_FLAMES,
        officer = 'Flame_Aubrey',
        officerClass = bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
        officerTalk = 'processEventAubrey01',
        turnInEvent = 'processEventAubrey03',
        rankField = 'gcRankUldah',
        before = bahamut.quest.grandCompany.immortalFlames.IT_KILLS_WITH_FIRE_ULDAH,
    },
}

-- A party member of rank Private Third Class or above has enlisted (quest sheet
-- column 53: rank 11); Recruit (127) has not.
local enlistedRank = 11
local recruitRank = 127

local ethelinda = 1001352
local guide = 1200104

-- The player's own version of the quest and its definition, or nil.
inForGarudaWakening.getHeldQuest = function(player)
    for questId in pairs(companies) do
        local activeQuest = player:getQuest(questId)
        if activeQuest ~= nil then
            return Quest.getByQuestId(questId), activeQuest
        end
    end

    return nil
end

-- The raid director's notice event: all three quests register it, so the
-- handler acts for whichever version the player holds.
local function raidNoticeOnEvent(player, director, eventName)
    local quest, activeQuest = inForGarudaWakening.getHeldQuest(player)
    if quest == nil or quest:getProg(player) ~= 10 then
        player:endEvent()
        return
    end

    bahamut.instanceRaid.runNotice(raidKey, player, director, eventName, activeQuest, function(clearedPlayer)
        if not bahamut.quest.isSameRun(quest, clearedPlayer, activeQuest, 10) then
            return
        end

        callClientFunction(clearedPlayer, 'executeCutScene', clearCutscene, activeQuest, true)
        quest:advanceTo(clearedPlayer, 15, 'raid:cleared')
    end)
end

-- Builds one company's version of the quest. Phases are the client's
-- sequence numbers (journal int1): 0, 5, 10, 15, then 30 for the report.
-- Retail's 20 (Cid at headquarters) and 25 (the leader's scene in the hall)
-- need actors that are not placed, so Louisoix sends the player straight to
-- the officer [DESIGN].
inForGarudaWakening.new = function(questId)
    local row = companies[questId]
    assert(row ~= nil, string.format('inForGarudaWakening.new: quest %s is not an In for Garuda Wakening version', tostring(questId)))

    local quest = Quest:new(questId)

    quest.flags =
    {
        BonusParty = 0,
    }

    quest.settlement = 'native'

    -- Seals from the client's quest_new_reward slot 5: 2000 at tier 1, 2500 at
    -- tier 2 (the company party). EXP from
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv
    quest.rewards =
    {
        ['completion:event'] = { exp = 6231, seal_company = row.company, seal_amount = 2000 },
        ['completion:bonus'] = { exp = 6231, seal_company = row.company, seal_amount = 2500 },
    }

    quest.canAcceptQuest = function(player)
        local rank = player[row.rankField] or 0
        return quest:isUntaken(player) and
            quest:meetsLevelRequirement(player) and
            player:hasCompletedQuest(row.before) and
            player.gcCurrent == row.company and
            rank >= enlistedRank and rank ~= recruitRank
    end

    quest.canCompleteQuest = function(player)
        return quest:getProg(player) == 35
    end

    local def = bahamut.instanceRaid.defs[raidKey]
    quest.contentAreas =
    {
        garuda =
        {
            path = '/Area/PrivateArea/Occupancy/RaidDungeonSimple',
            actor = def.actor,
            content = def.areaName,
            director = def.director,
            contentZoneId = def.zoneId,
            maxPartySize = def.partySize,
        },
    }

    quest.phases =
    {
        [0] = { enpcs = { bahamut.enpcClass.LOUISOIX, { enpc = ethelinda, icon = bahamut.questIcon.MAP } } },
        [5] = { enpcs = { { enpc = bahamut.enpcClass.LOUISOIX, icon = bahamut.questIcon.MAP } } },
        [10] = { enpcs = { bahamut.enpcClass.LOUISOIX, { enpc = guide, icon = bahamut.questIcon.MAP } } },
        [15] = { enpcs = { { enpc = bahamut.enpcClass.LOUISOIX, icon = bahamut.questIcon.MAP } } },
        [30] = { enpcs = { { enpc = row.officerClass, icon = bahamut.questIcon.PLATE }, bahamut.enpcClass.LOUISOIX } },
        -- Completion, past the last journal step.
        [35] = {},
    }

    -- int2 the Vortex Feather after the Quarrymill scene, int3 the Vortex
    -- Catcher from Louisoix until the clear.
    quest.getJournalInformation = function(player, activeQuest)
        local prog = quest:getProg(player)
        return prog == 5 and 1 or 0, prog == 10 and 1 or 0
    end

    quest.onEventStarted = raidNoticeOnEvent

    -- a3 is the company; 1 is the "you beat Ifrit" line (It Kills with Fire is
    -- required here).
    local function louisoixOfferOnTrigger(player, npc)
        return quest:sequence(
            quest:event('processEventStart', 0, row.company, 1)
                :actor(getStaticActorById(bahamut.actorId.QUEST_MASK + questId)):expect(1),
            quest:lambda(function(acceptingPlayer)
                acceptingPlayer:addQuest(questId)
                if acceptingPlayer:getQuest(questId) == nil then
                    return true
                end

                quest:advanceTo(acceptingPlayer, 0, 'quest:start')
                return true
            end))
    end

    local function step(player, activeQuest, to, milestone, ...)
        local progFrom = quest:getProg(player)
        quest:delegate(player, activeQuest, ...)
        player:endEvent()
        if bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
            quest:advanceTo(player, to, milestone)
        end
    end

    -- Retail plays the Quarrymill scene (gc010410) from a push at the spot;
    -- Ethelinda, who stands there, plays it instead [DESIGN].
    local function quarrymillOnTrigger(player, npc, activeQuest)
        step(player, activeQuest, 5, 'quarrymill:seen', 'processEventNQ')
    end

    local function louisoixCatcherOnTrigger(player, npc, activeQuest)
        step(player, activeQuest, 10, 'catcher:given', 'processEventLouisoix01')
    end

    local function louisoixReportOnTrigger(player, npc, activeQuest)
        step(player, activeQuest, 30, 'louisoix:reported', 'processEventLouisoix03', row.company)
    end

    local function guideRaidOnTrigger(player, npc, activeQuest)
        local entrants = bahamut.instanceRaid.getEntrants(player, raidKey)
        if entrants == nil then
            player:endEvent()
            return
        end

        local progFrom = quest:getProg(player)
        local answer = callClientFunction(player, 'askEnterInstanceRaid', def.contentId)
        player:endEvent()
        if answer ~= true and answer ~= 1 then
            return
        end

        if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
            return
        end

        -- Tier 2 of the reward: every entrant enlisted in the speaker's company.
        quest:setFlag(activeQuest, 'BonusParty',
            bahamut.grandCompany.partyMatches(player, row.company, bahamut.instanceRaid.defs[raidKey].partySize))
        bahamut.instanceRaid.enter(raidKey, player, entrants, function(enteringPlayer, ids)
            return quest:createContentArea(enteringPlayer, 'garuda', ids)
        end)
    end

    -- a3 is the reward tier: 2 adds the bonus-party line.
    local function officerTurnInOnTrigger(player, npc, activeQuest)
        local owned = player:getQuest(questId)
        local progFrom = quest:getProg(player)
        local bonus = quest:getFlag(activeQuest, 'BonusParty')
        quest:delegate(player, activeQuest, row.turnInEvent, bonus and 2 or 1)
        quest:transition(player,
            {
                milestone = bonus and 'completion:bonus' or 'completion:event',
                prog = { from = progFrom, to = 35 },
                journal = { phase = 35 },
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

    local function section(prog, entries)
        local result = { priority = bahamut.questPriority.OFFER, check = isProg(prog) }
        for zoneId, npcs in pairs(entries) do
            result[zoneId] = npcs
        end

        return result
    end

    local louisoixZone = bahamut.zone.GRIDANIA_206

    quest.offers =
    {
        {
            [louisoixZone] =
            {
                ['Louisoix'] =
                {
                    onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                    onTrigger = louisoixOfferOnTrigger,
                },
            },
        },
    }

    quest.sections =
    {
        section(0,
            {
                [louisoixZone] = { ['Louisoix'] = quest:progressEvent('processEventStartAfter') },
                [bahamut.zone.SOUTH_SHROUD] = { ['Ethelinda'] = { onTrigger = quarrymillOnTrigger } },
            }),
        section(5,
            {
                [louisoixZone] = { ['Louisoix'] = { onTrigger = louisoixCatcherOnTrigger } },
            }),
        section(10,
            {
                [louisoixZone] = { ['Louisoix'] = quest:progressEvent('processEventLouisoix02') },
                [bahamut.zone.COERTHAS_CENTRAL_HIGHLANDS] =
                {
                    ['Ixali_Beastman_Aetheryte'] = { onTrigger = guideRaidOnTrigger },
                },
            }),
        section(15,
            {
                [louisoixZone] = { ['Louisoix'] = { onTrigger = louisoixReportOnTrigger } },
                [row.zoneId] = { [row.officer] = quest:progressEvent(row.officerTalk) },
            }),
        section(30,
            {
                [louisoixZone] = { ['Louisoix'] = quest:progressEvent('processEventLouisoix04', row.company) },
                [row.zoneId] =
                {
                    [row.officer] =
                    {
                        onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                        onTrigger = officerTurnInOnTrigger,
                    },
                },
            }),
    }

    return quest
end

return inForGarudaWakening
