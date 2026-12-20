-----------------------------------
-- Spec: Quest Content Area
-----------------------------------

local function newFactoryProbe()
    local probe = { area = {} }
    probe.factory =
    {
        createContentArea = function(_self, ...)
            probe.received = { ... }
            probe.argumentCount = select('#', ...)
            return probe.area
        end,
    }
    return probe
end

describe('quest content-area declaration', function()
    it('uses each declared wire string in the native call shape', function()
        local probe = newFactoryProbe()
        local player = { getZone = function() return probe.factory end }

        local quest = Quest:new(
            990005, 'Quest/QuestDirectorReadable001')
        quest.contentArea =
        {
            path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
            actor = 'readable01',
            content = 'SimpleContentReadable001',
        }

        assert(quest:createContentArea(player) == probe.area,
            'Quest should return the native content area unchanged')
        assert(probe.received[1] == player and
            probe.received[2] == quest.contentArea.path and
            probe.received[3] == quest.contentArea.actor and
            probe.received[4] == quest.contentArea.content and
            probe.received[5] == quest.directorClassPath,
            'content-area declaration must preserve every wire string and order')
    end)

    it('rejects incomplete and expanded declarations', function()
        local player =
        {
            getZone = function()
                return { createContentArea = function() end }
            end,
        }
        local quest = Quest:new(
            990006, 'Quest/QuestDirectorReadable002')

        quest.contentArea = { path = 'area', actor = 'actor' }
        assert(not pcall(function() quest:createContentArea(player) end),
            'content name is required')
        quest.contentArea.content = 'content'
        quest.contentArea.zone = 'duplicate'
        assert(not pcall(function() quest:createContentArea(player) end),
            'unknown declaration fields must be rejected')
    end)

    it('resolves a named declaration by name', function()
        local probe = newFactoryProbe()
        local player = { getZone = function() return probe.factory end }

        local quest = Quest:new(
            990007, 'Quest/QuestDirectorReadable003')
        quest.contentAreas =
        {
            arena =
            {
                path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
                actor = 'Readable103',
                content = 'SimpleContentReadable103',
            },
            escort =
            {
                path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
                actor = 'Readable104',
                content = 'SimpleContentReadable104',
            },
        }

        assert(quest:createContentArea(player, 'escort') == probe.area,
            'named lookup should return the native content area')
        assert(probe.received[1] == player and
            probe.received[2] == quest.contentAreas.escort.path and
            probe.received[3] == quest.contentAreas.escort.actor and
            probe.received[4] == quest.contentAreas.escort.content and
            probe.received[5] == quest.directorClassPath,
            'named declaration must preserve every wire string and order')
    end)

    it('omits the content zone unless the declaration carries one', function()
        local probe = newFactoryProbe()
        local player = { getZone = function() return probe.factory end }

        local quest = Quest:new(
            990008, 'Quest/QuestDirectorReadable004')
        quest.contentAreas =
        {
            plain =
            {
                path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
                actor = 'Readable105',
                content = 'SimpleContentReadable105',
            },
            zoned =
            {
                path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
                actor = 'Readable106',
                content = 'SimpleContentReadable106',
                contentZoneId = 150,
            },
        }

        quest:createContentArea(player, 'plain')
        assert(probe.argumentCount == 5,
            'an undeclared content zone must not append a sixth argument, got '
            .. tostring(probe.argumentCount))

        quest:createContentArea(player, 'zoned')
        assert(probe.argumentCount == 6 and probe.received[6] == 150,
            'a declared content zone must ride the sixth argument, got '
            .. tostring(probe.received[6]))
    end)

    it('lets a declared director override the quest director', function()
        local probe = newFactoryProbe()
        local player = { getZone = function() return probe.factory end }

        local quest = Quest:new(
            990009, 'Quest/QuestDirectorReadable005')
        quest.contentAreas =
        {
            escort =
            {
                path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
                actor = 'Readable107',
                content = 'SimpleContentReadable107',
                director = 'Quest/QuestDirectorReadable105',
            },
        }

        quest:createContentArea(player, 'escort')
        assert(probe.received[5] == 'Quest/QuestDirectorReadable105',
            'the declared director must win over the quest director, got '
            .. tostring(probe.received[5]))
    end)

    it("routes from='currentArea' to the player's area factory", function()
        local areaProbe = newFactoryProbe()
        local zoneProbe = newFactoryProbe()
        local player =
        {
            currentArea = areaProbe.factory,
            getZone = function() return zoneProbe.factory end,
        }

        local quest = Quest:new(
            990010, 'Quest/QuestDirectorReadable006')
        quest.contentAreas =
        {
            escort =
            {
                path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
                actor = 'Readable108',
                content = 'SimpleContentReadable108',
                from = 'currentArea',
                contentZoneId = 170,
            },
        }

        assert(quest:createContentArea(player, 'escort') == areaProbe.area,
            'currentArea sourcing should use the area factory')
        assert(zoneProbe.received == nil,
            'currentArea sourcing must not reach the zone factory')
        assert(areaProbe.argumentCount == 6 and areaProbe.received[6] == 170,
            'currentArea sourcing must still carry the content zone')
    end)

    it('names the quest and the miss when a named area is absent', function()
        local probe = newFactoryProbe()
        local player = { getZone = function() return probe.factory end }

        local quest = Quest:new(
            990011, 'Quest/QuestDirectorReadable007')
        quest.contentAreas =
        {
            arena =
            {
                path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
                actor = 'Readable109',
                content = 'SimpleContentReadable109',
            },
        }

        local ok, err = pcall(function()
            quest:createContentArea(player, 'escort')
        end)
        assert(not ok, 'a missing named area must raise')
        assert(tostring(err):find('990011', 1, true) ~= nil and
            tostring(err):find('escort', 1, true) ~= nil,
            'the miss must name the quest and the area, got ' .. tostring(err))
    end)

    it('requires a name when only named declarations exist', function()
        local probe = newFactoryProbe()
        local player = { getZone = function() return probe.factory end }

        local quest = Quest:new(
            990012, 'Quest/QuestDirectorReadable008')
        quest.contentAreas =
        {
            arena =
            {
                path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
                actor = 'Readable110',
                content = 'SimpleContentReadable110',
            },
        }

        assert(not pcall(function() quest:createContentArea(player) end),
            'named declarations must force an explicit name')
    end)

    it('admits a party through the party factory only when entrants are named', function()
        local probe = newFactoryProbe()
        probe.factory.createPartyContentArea = function(_self, ...)
            probe.partyReceived = { ... }
            probe.partyArgumentCount = select('#', ...)
            return probe.area
        end
        local partyCap = nil
        local live = { { actorId = 0x200 }, { actorId = 0x300 } }
        local player =
        {
            getZone = function() return probe.factory end,
            getPartyEntrants = function(_self, maxPartySize)
                partyCap = maxPartySize
                return live
            end,
        }

        local quest = Quest:new(
            990013, 'Quest/QuestDirectorReadable009')
        quest.contentAreas =
        {
            trial =
            {
                path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
                actor = 'Readable111',
                content = 'SimpleContentReadable111',
                contentZoneId = 154,
                maxPartySize = 3,
            },
            solo =
            {
                path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
                actor = 'Readable112',
                content = 'SimpleContentReadable112',
            },
        }

        local entrants = quest:getContentEntrants(player, 'trial')
        assert(partyCap == 3 and #entrants == 2 and entrants[1] == 0x200 and entrants[2] == 0x300,
            'entrants are the members\' actor ids under the declared cap')
        assert(#quest:getContentEntrants(player, 'solo') == 0,
            'an undeclared cap enters alone without asking the party')

        quest:createContentArea(player, 'trial', entrants)
        assert(probe.received == nil, 'a party entry must not take the solo factory')
        assert(probe.partyArgumentCount == 8 and probe.partyReceived[1] == player and
            probe.partyReceived[2] == entrants and probe.partyReceived[3] == 3 and
            probe.partyReceived[4] == quest.contentAreas.trial.path and
            probe.partyReceived[8] == 154,
            'the party factory takes the entrants and cap before the solo shape')

        live = {}
        quest:createContentArea(player, 'trial', {})
        assert(probe.argumentCount == 6, 'a speaker still alone keeps the solo call shape')
    end)

    it('refuses a solo entry whose speaker came to lead a party during the prompt', function()
        local probe = newFactoryProbe()
        probe.factory.createPartyContentArea = function()
            probe.partyCalled = true
            return probe.area
        end
        local live = function() return {} end
        local player =
        {
            getZone = function() return probe.factory end,
            getPartyEntrants = function() return live() end,
        }
        local quest = Quest:new(
            990015, 'Quest/QuestDirectorReadable011')
        quest.contentAreas =
        {
            trial =
            {
                path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
                actor = 'Readable114',
                content = 'SimpleContentReadable114',
                maxPartySize = 3,
            },
        }

        local entrants = quest:getContentEntrants(player, 'trial')
        assert(entrants ~= nil and #entrants == 0, 'the prompt sees a solo speaker')
        for _, roster in ipairs(
            {
                function() return { { actorId = 0x200 } } end,
                function() return nil, 'partyTooLarge' end,
            }) do
            live = roster
            assert(quest:createContentArea(player, 'trial', entrants) == nil,
                'a party formed during the prompt must not enter')
        end

        assert(probe.received == nil and not probe.partyCalled,
            'a refused entry must not reach either factory')
    end)

    it('relays a party refusal and rejects an invalid cap', function()
        local player =
        {
            getZone = function() return newFactoryProbe().factory end,
            getPartyEntrants = function() return nil, 'memberNotReady', 0x300 end,
        }
        local quest = Quest:new(
            990014, 'Quest/QuestDirectorReadable010')
        quest.contentAreas =
        {
            trial =
            {
                path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
                actor = 'Readable113',
                content = 'SimpleContentReadable113',
                maxPartySize = 3,
            },
        }

        local entrants, code, memberActorId = quest:getContentEntrants(player, 'trial')
        assert(entrants == nil and code == 'memberNotReady' and memberActorId == 0x300,
            'a refusal names its code and the unready member')
        assert(not pcall(function()
            quest:createContentArea(player, 'trial', { 0x200, 0x300, 0x400 })
        end), 'more entrants than the cap admits must raise')

        for _, cap in ipairs({ 0, 9, 2.5, '3' }) do
            quest.contentAreas.trial.maxPartySize = cap
            assert(not pcall(function() quest:getContentEntrants(player, 'trial') end),
                'cap ' .. tostring(cap) .. ' must be rejected')
        end
    end)
end)
