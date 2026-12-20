-----------------------------------
-- Spec: In for Garuda Wakening
-----------------------------------

dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/grand_company.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/weather.lua')
dofile('scripts/enum/music.lua')
dofile('scripts/enum/animation.lua')
dofile('scripts/data/instance_raids.lua')
dofile('scripts/globals/instance_raid.lua')
dofile('scripts/quests/grand_company/common/in_for_garuda_wakening.lua')

local versions =
{
    {
        path = 'scripts/quests/grand_company/maelstrom/11_In_for_Garuda_Wakening_Limsa_Lominsa.lua',
        questId = bahamut.quest.grandCompany.maelstrom.IN_FOR_GARUDA_WAKENING_LIMSA_LOMINSA,
        company = bahamut.grandCompany.MAELSTROM,
        zoneId = bahamut.zone.MAELSTROM_COMMAND,
        officer = 'Storm_Guincum',
        officerClass = bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM,
    },
    {
        path = 'scripts/quests/grand_company/twin_adder/11_In_for_Garuda_Wakening_Gridania.lua',
        questId = bahamut.quest.grandCompany.twinAdder.IN_FOR_GARUDA_WAKENING_GRIDANIA,
        company = bahamut.grandCompany.TWIN_ADDER,
        zoneId = bahamut.zone.ADDERS_NEST,
        officer = 'Serpent_Fulke',
        officerClass = bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE,
    },
    {
        path = 'scripts/quests/grand_company/immortal_flames/11_In_for_Garuda_Wakening_Uldah.lua',
        questId = bahamut.quest.grandCompany.immortalFlames.IN_FOR_GARUDA_WAKENING_ULDAH,
        company = bahamut.grandCompany.IMMORTAL_FLAMES,
        zoneId = bahamut.zone.HALL_OF_FLAMES,
        officer = 'Flame_Aubrey',
        officerClass = bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
    },
}

describe('In for Garuda Wakening declarations', function()
    for _, version in ipairs(versions) do
        it('declares the shared steps for quest ' .. version.questId, function()
            local quest = bahamut.test.msq.loadFixtureScript(version.path)
            assert(quest.questId == version.questId)
            assert(quest.rewards['completion:event'].seal_company == version.company)
            assert(quest.rewards['completion:event'].seal_amount == 2000)
            assert(quest.rewards['completion:bonus'].seal_amount == 2500)
            assert(quest.rewards['completion:event'].exp == 6231)
            assert(quest.rewards['completion:bonus'].exp == 6231)
            assert(quest.offers[1][bahamut.zone.GRIDANIA_206]['Louisoix'].onSpawnGraphic ==
                bahamut.questGraphic.AVAILABLE)
            assert(quest.phases[30].enpcs[1].enpc == version.officerClass)
            assert(quest.phases[30].enpcs[1].icon == bahamut.questIcon.PLATE)
            assert(quest.phases[35] ~= nil)

            local area = quest.contentAreas.garuda
            assert(area.path == '/Area/PrivateArea/Occupancy/RaidDungeonSimple')
            assert(area.actor == 'The_Howling_Eye/In_for_Garuda_Wakening')
            assert(area.content == 'SimpleContentGcLesserGaruda')
            assert(area.director == 'InstanceRaid/InstanceRaidLesserGaruda')
            assert(area.contentZoneId == bahamut.zone.THE_HOWLING_EYE)
            assert(area.maxPartySize == 8)
        end)
    end

    it('enters the raid from the Ixali aetheryte at step 10', function()
        local quest = bahamut.test.msq.loadFixtureScript(versions[2].path)
        local found = false
        for _, section in ipairs(quest.sections) do
            local zone = section[bahamut.zone.COERTHAS_CENTRAL_HIGHLANDS]
            if zone and zone['Ixali_Beastman_Aetheryte'] then
                assert(section.check(nil, 10) and not section.check(nil, 15))
                found = true
            end
        end

        assert(found)
    end)

    it('routes the raid director to an In for Garuda Wakening version', function()
        for _, version in ipairs(versions) do
            bahamut.test.msq.loadFixtureScript(version.path)
        end

        local director = bahamut.director._byClassPath['InstanceRaid/InstanceRaidLesserGaruda']
        assert(director ~= nil and director.onEventStarted ~= nil)
    end)

    it('reports the Vortex Feather and Catcher in the journal', function()
        local quest = bahamut.test.msq.loadFixtureScript(versions[1].path)
        local prog = 5
        local player = { getCharVar = function(_self, name) return name:match('Prog$') and prog or 0 end }
        player.getQuest = function() return player end
        local feather, catcher = quest.getJournalInformation(player, player)
        assert(feather == 1 and catcher == 0)
        prog = 10
        feather, catcher = quest.getJournalInformation(player, player)
        assert(feather == 0 and catcher == 1)
    end)
end)
