-----------------------------------
-- Spec: It Kills with Fire
-----------------------------------

dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/grand_company.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/bnpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/weather.lua')
dofile('scripts/enum/music.lua')
dofile('scripts/data/instance_routes.lua')
dofile('scripts/enum/animation.lua')
dofile('scripts/data/instance_raids.lua')
dofile('scripts/tests/helpers/log_sandbox.lua')
dofile('scripts/quests/grand_company/common/it_kills_with_fire.lua')

local versions =
{
    {
        path = 'scripts/quests/grand_company/maelstrom/08_It_Kills_with_Fire_Limsa_Lominsa.lua',
        questId = bahamut.quest.grandCompany.maelstrom.IT_KILLS_WITH_FIRE_LIMSA_LOMINSA,
        company = bahamut.grandCompany.MAELSTROM,
        zoneId = bahamut.zone.MAELSTROM_COMMAND,
        officer = 'Storm_Guincum',
        officerClass = bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM,
    },
    {
        path = 'scripts/quests/grand_company/twin_adder/08_It_Kills_with_Fire_Gridania.lua',
        questId = bahamut.quest.grandCompany.twinAdder.IT_KILLS_WITH_FIRE_GRIDANIA,
        company = bahamut.grandCompany.TWIN_ADDER,
        zoneId = bahamut.zone.ADDERS_NEST,
        officer = 'Serpent_Fulke',
        officerClass = bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE,
    },
    {
        path = 'scripts/quests/grand_company/immortal_flames/08_It_Kills_with_Fire_Uldah.lua',
        questId = bahamut.quest.grandCompany.immortalFlames.IT_KILLS_WITH_FIRE_ULDAH,
        company = bahamut.grandCompany.IMMORTAL_FLAMES,
        zoneId = bahamut.zone.HALL_OF_FLAMES,
        officer = 'Flame_Aubrey',
        officerClass = bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
    },
}

-- A player whose CharVars live in one table; the quest handle reads the same table.
local function newFakePlayer(questId, prog, flags)
    local vars = {}
    local player = {}
    function player:getCharVar(name)
        return vars[name] or 0
    end

    function player:getQuest(id)
        if id == questId then
            return player
        end
    end

    local quest = Quest.getByQuestId(questId)
    vars[quest.varPrefix .. 'Prog'] = prog
    for _, flag in ipairs(flags) do
        vars[quest.varPrefix .. flag] = 1
    end

    return player
end

describe('It Kills with Fire declarations', function()
    for _, version in ipairs(versions) do
        it('declares the shared steps for quest ' .. version.questId, function()
            local quest = bahamut.test.msq.loadFixtureScript(version.path)
            assert(quest.questId == version.questId)
            assert(quest.rewards['completion:event'].exp == 3040)
            assert(quest.rewards['completion:event'].seal_company == version.company)
            assert(quest.rewards['completion:event'].seal_amount == 1000)
            assert(quest.rewards['completion:bonus'].seal_amount == 1500)
            assert(quest.offers[1][version.zoneId][version.officer].onSpawnGraphic == bahamut.questGraphic.AVAILABLE)

            local markers = bahamut.journalMarker.itKillsWithFireLimsaLominsa
            assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.LOUISOIX)
            assert(quest.phases[0].markers[1] == markers.LOUISOIX)
            assert(#quest.phases[1].markers == 6)
            assert(quest.phases[3].markers[1] == markers.VOIDTONGUE_AHZABB_CHAH)
            assert(quest.phases[7].enpcs[1].enpc == version.officerClass)
            assert(quest.phases[7].enpcs[1].icon == bahamut.questIcon.PLATE)

            local area = quest.contentAreas.ifrit
            assert(area.path == '/Area/PrivateArea/Occupancy/RaidDungeonSimple')
            assert(area.actor == 'The_Bowl_of_Embers/It_Kills_with_Fire')
            assert(area.content == 'SimpleContentGcLesserIfrit')
            assert(area.director == 'InstanceRaid/InstanceRaidLesserIfrit')
            assert(area.contentZoneId == bahamut.zone.THE_BOWL_OF_EMBERS)
            assert(area.maxPartySize == 4)
        end)
    end

    it('routes the raid director to an It Kills with Fire version', function()
        for _, version in ipairs(versions) do
            bahamut.test.msq.loadFixtureScript(version.path)
        end

        local director = bahamut.director._byClassPath['InstanceRaid/InstanceRaidLesserIfrit']
        assert(director ~= nil and director.onEventStarted ~= nil)
    end)

    it('reports the crystals and the string parameter in the journal', function()
        local version = versions[2]
        local quest = bahamut.test.msq.loadFixtureScript(version.path)

        local gathering = newFakePlayer(version.questId, 1, { 'WindCrystal', 'IceCrystal', 'FireCrystal' })
        local a, b, c, d, e, held = quest.getJournalInformation(gathering, gathering)
        assert(a == 1 and b == 0 and c == 0 and d == 0 and e == 1)
        assert(held == 'a')

        local merged = newFakePlayer(version.questId, 3, { 'WindCrystal' })
        a, b, c, d, e, held = quest.getJournalInformation(merged, merged)
        assert(a == 0 and held == 'b')

        local armed = newFakePlayer(version.questId, 5, { 'InfernoFlambeau' })
        a, b, c, d, e, held = quest.getJournalInformation(armed, armed)
        assert(held == 'c')
        assert(type(held) == 'string', 'the 7th journal parameter is compared as a string')
    end)

    it('keeps the raid entry and battle song selections', function()
        local version = versions[1]
        local quest = bahamut.test.msq.loadFixtureScript(version.path)
        local player = newFakePlayer(version.questId, 5, {})
        local songs = {}
        player.getServerTime = function() return 100 end
        player.getZone = function() return { setWeather = function() end } end
        player.changeMusic = function(_self, mode, song)
            songs[#songs + 1] = { mode = mode, song = song }
        end
        player.endEvent = function() end

        -- Stop after opening presentation, before the encounter's signal wait.
        -- The opening is instance_raid's, which calls the global client verb.
        local handler = quest.onEventStarted
        local originalEnv = getfenv(handler)
        local env = setmetatable(
            {
                callClientFunction = function() end,
                bahamut = setmetatable(
                    { quest = { isSameRun = function() return false end } },
                    { __index = bahamut }),
            }, { __index = originalEnv })
        setfenv(handler, env)
        local savedClientFunction = callClientFunction
        rawset(_G, 'callClientFunction', function() end)
        local ok, err = pcall(handler, player, {}, 'raidPlayerNoticeEvent')
        rawset(_G, 'callClientFunction', savedClientFunction)
        setfenv(handler, originalEnv)
        assert(ok, err)
        assert(#songs == 2)
        assert(songs[1].mode == 4 and songs[1].song == 7,
            'raid arrival should keep song 7 and fade mode 4')
        assert(songs[2].mode == 1 and songs[2].song == 23,
            'raid battle should keep song 23 and immediate mode 1')
    end)

    it('finishes the area and logs a warning when the exit has no owner', function()
        local lines = {}
        local savedLog = bahamut.log
        bahamut.log = bahamut.test.log.new(lines)
        local finished = 0
        local area = { contentFinished = function() finished = finished + 1 end }
        local ok, err = pcall(bahamut.itKillsWithFire.exitRaid, area, 'clear', nil)
        bahamut.log = savedLog
        assert(ok, err)
        assert(finished == 1, 'the area should still finish without an owner')
        assert(#lines == 1 and lines[1].level == 'warn'
            and lines[1].message:find('no owner passed', 1, true) ~= nil,
            'the missing owner should log one warning')
    end)
end)
