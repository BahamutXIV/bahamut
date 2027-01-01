-----------------------------------
-- Spec: Quest journal replies
-----------------------------------

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/grand_company.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/bnpc_class.lua')
dofile('scripts/enum/npc_linkshell.lua')
dofile('scripts/enum/action.lua')
dofile('scripts/data/instance_routes.lua')
dofile('scripts/data/company_field_posts.lua')
dofile('scripts/globals/interaction/quest_items.lua')

describe('quest journal replies', function()
    local commandPath = 'scripts/commands/client/RequestQuestJournalCommand.lua'

    -- Runs the real command for one held quest and returns the reply it sends.
    local function request(path, phase, held, mapCode)
        local quest = bahamut.test.msq.loadFixtureScript(path)
        local command = assert(loadfile(commandPath))
        setfenv(command, setmetatable(
            {
                Quest = { getByQuestId = function() return quest end },
            }, { __index = _G }))

        local heldIds = {}
        for _, itemId in ipairs(held) do
            heldIds[itemId] = true
        end

        local owned =
        {
            getQuestId = function() return quest.questId end,
            getPhase = function() return phase end,
            getCounter = function() return 0 end,
        }
        local replies = {}
        local player =
        {
            getQuest = function() return owned end,
            getItemPackage = function(_, package)
                assert(package == bahamut.inventoryLocation.KEYITEMS)
                return { hasItem = function(_, itemId) return heldIds[itemId] == true end }
            end,
            sendUserData = function(_, ...)
                replies[#replies + 1] = { count = select('#', ...), ... }
            end,
            endEvent = function() end,
        }

        command().onEventStarted(player, nil, 'commandRequest', quest.questId, mapCode)
        assert(#replies == 1, 'one journal reply')
        return replies[1]
    end

    local function expectReply(reply, expected)
        assert(reply.count == #expected, 'reply carries ' .. reply.count .. ' values, expected ' .. #expected)
        for index, value in ipairs(expected) do
            assert(reply[index] == value,
                'reply value ' .. index .. ' is ' .. tostring(reply[index]) .. ', expected ' .. tostring(value))
        end
    end

    -- xivl-captures:studies/quest-journal-map-wire/derived/evidence-map.md packets 75 and 96.
    it('replays the captured Penultimate Prank total and marker', function()
        local path = 'scripts/quests/side/The_Penultimate_Prank.lua'
        expectReply(request(path, 0, {}), { 'requestedData', 'qtdata', 110658, 0, 0, 0, 0, 0, 8 })
        expectReply(request(path, 0, {}, 2), { 'requestedData', 'qtmap', 110658, 11065801 })
    end)

    it('returns the original Lance of Fury marker while the hunt is active', function()
        expectReply(request('scripts/quests/job/drg/02_Lance_of_Fury.lua', 0, {}, 1),
            { 'requestedData', 'qtmap', 111322, 11226101 })
    end)

    it('omits the Lance of Fury marker once the hunt is finished', function()
        local reply = request('scripts/quests/job/drg/02_Lance_of_Fury.lua', 1, {}, 1)
        assert(reply.count == 4)
        assert(reply[1] == 'requestedData' and reply[2] == 'qtmap' and reply[3] == 111322)
        assert(reply[4] == nil)
    end)

    it('flags each held Arms Race contract', function()
        local path = 'scripts/quests/grand_company/immortal_flames/04_Arms_Race.lua'
        local woolvale = bahamut.item.WOOLVALE_ARMS_CONTRACT
        local straightEdge = bahamut.item.STRAIGHT_EDGE_TRADERS_CONTRACT
        local gigas = bahamut.item.GIGAS_FORGE_CONTRACT
        for _, case in ipairs(
            {
                { held = {},                                flags = { 0, 0, 0 } },
                { held = { woolvale },                      flags = { 1, 0, 0 } },
                { held = { straightEdge },                  flags = { 0, 1, 0 } },
                { held = { woolvale, straightEdge, gigas }, flags = { 1, 1, 1 } },
            }) do
            expectReply(request(path, 2, case.held),
                { 'requestedData', 'qtdata', 111804, 2, case.flags[1], case.flags[2], case.flags[3], 0, 0 })
        end
    end)

    it('returns the original Unfading Scars marker while the hunt is active', function()
        expectReply(request('scripts/quests/job/drg/03_Unfading_Scars.lua', 0, {}, 1),
            { 'requestedData', 'qtmap', 111323, 11226201 })
    end)

    it('omits the Unfading Scars marker once the hunt is finished', function()
        local reply = request('scripts/quests/job/drg/03_Unfading_Scars.lua', 1, {}, 1)
        assert(reply.count == 4)
        assert(reply[1] == 'requestedData' and reply[2] == 'qtmap' and reply[3] == 111323)
        assert(reply[4] == nil)
    end)

    it('sends the empty campaign values as separate numbers', function()
        for questId, name in pairs({ [111805] = '05_Burning_Man', [111806] = '06_Know_Your_Enemy' }) do
            expectReply(request('scripts/quests/grand_company/immortal_flames/' .. name .. '.lua', 0, {}),
                { 'requestedData', 'qtdata', questId, 0, 0, 0, 0, 0, 0 })
        end
    end)

    for _, row in ipairs(
        {
            { questId = 111604, name = '04_The_Mail_Must_Get_Through', first = 'IMPERIAL_LETTER',     second = 'MAGITEK_DESIGNS' },
            { questId = 111605, name = '05_Their_Finest_Hour',         first = 'CEREMONY_INVITATION', second = 'EARTHBREAKER' },
        }) do
        it('flags the held quest items of ' .. row.questId, function()
            local path = 'scripts/quests/grand_company/twin_adder/' .. row.name .. '.lua'
            local first = bahamut.item[row.first]
            local second = bahamut.item[row.second]
            for _, case in ipairs(
                {
                    { held = {},                flags = { 0, 0 } },
                    { held = { first },         flags = { 1, 0 } },
                    { held = { second },        flags = { 0, 1 } },
                    { held = { first, second }, flags = { 1, 1 } },
                }) do
                expectReply(request(path, 3, case.held),
                    { 'requestedData', 'qtdata', row.questId, 3, case.flags[1], case.flags[2] })
            end
        end)
    end
end)
