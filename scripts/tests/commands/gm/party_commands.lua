-----------------------------------
-- Spec: GM Party Commands
-----------------------------------

dofile('scripts/enum/message_type.lua')

local function loadCommand(name, worldManager, bahamutExtras)
    local env = {}
    for _, global in ipairs({ 'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next', 'math', 'string', 'table', 'assert', 'setmetatable', 'getmetatable' }) do
        env[global] = _G[global]
    end

    env.bahamut = { messageType = bahamut.messageType, gameMessage = bahamut.gameMessage }
    for key, value in pairs(bahamutExtras or {}) do
        env.bahamut[key] = value
    end

    env._G              = env
    env.getWorldManager = function() return worldManager end
    local utilsChunk    = assert(loadfile('scripts/utils/utils.lua'))
    setfenv(utilsChunk, env)
    utilsChunk()
    local gmCommandsChunk = assert(loadfile('scripts/globals/gm_commands.lua'))
    setfenv(gmCommandsChunk, env)
    gmCommandsChunk()
    local chunk = assert(loadfile('scripts/commands/gm/' .. name .. '.lua'))
    setfenv(chunk, env)
    return chunk()
end

local function newPlayer(messages, actorId, name)
    return
    {
        actorId = actorId,
        getName = function() return name end,
        getContentGroupId = function() return 0 end,
        getPrivateArea = function() return nil end,
        isReadyForPositionChange = function() return true end,
        sendMessage = function(_self, channel, sender, text)
            messages[#messages + 1] = { channel = channel, sender = sender, text = text }
        end,
    }
end

describe('party GM command', function()
    local calls, messages, caller, command

    before_each(function()
        calls = {}
        messages = {}
        caller = newPlayer(messages, 100, 'Caller')
        local worldManager = {}
        for _, request in ipairs(
            {
                'requestWorldPartyInvite', 'requestWorldPartyJoin', 'requestWorldPartyKick',
                'requestWorldPartyPromote', 'requestWorldPartyLeave', 'requestWorldPartyDisband',
            }) do
            worldManager[request] = function(_self, ...) calls[#calls + 1] = { request = request, args = { ... } } end
        end

        command = loadCommand('party', worldManager)
    end)

    it('refuses a name holding a control character before reaching the world', function()
        command.onTrigger(caller, 'invite Bad\nName')
        assert(#calls == 0 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR)
    end)

    it('sends each verb to its world request with the caller and the typed name', function()
        for _, case in ipairs(
            {
                { 'invite Multi Word', 'requestWorldPartyInvite',  'Requested a party invite to Multi Word.',   'Multi Word' },
                { 'join Leader',       'requestWorldPartyJoin',    'Requested joining the party of Leader.',    'Leader' },
                { 'kick Member',       'requestWorldPartyKick',    'Requested removing Member from the party.', 'Member' },
                { 'leader Member',     'requestWorldPartyPromote', 'Requested making Member the party leader.', 'Member' },
            }) do
            calls = {}
            messages = {}
            caller = newPlayer(messages, 100, 'Caller')
            command.onTrigger(caller, case[1])
            assert(#calls == 1 and calls[1].request == case[2], case[1])
            assert(calls[1].args[1] == caller and calls[1].args[2] == case[4], case[1])
            assert(#messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM and
                messages[1].sender == '[party] ' and messages[1].text == case[3],
                tostring(messages[1] and messages[1].text))
        end
    end)

    it('sends leave and disband with only the caller', function()
        command.onTrigger(caller, 'leave')
        command.onTrigger(caller, 'DISBAND')
        assert(#calls == 2 and calls[1].request == 'requestWorldPartyLeave' and
            calls[2].request == 'requestWorldPartyDisband')
        assert(#calls[1].args == 1 and calls[1].args[1] == caller and #calls[2].args == 1)
        assert(messages[1].text == 'Requested leaving the party.' and
            messages[2].text == 'Requested disbanding the party.')
    end)

    it('refuses a missing target, an unknown verb and a stray target', function()
        for _, case in ipairs(
            {
                { 'invite',          '"invite" needs a player name.' },
                { 'kick   ',         '"kick" needs a player name.' },
                { 'wave Someone',    'Unknown party verb "wave".' },
                { 'leave Someone',   '"leave" takes no player name.' },
                { 'disband Someone', '"disband" takes no player name.' },
                { '',                'A party verb is required.' },
            }) do
            messages = {}
            caller = newPlayer(messages, 100, 'Caller')
            command.onTrigger(caller, case[1])
            assert(#messages == 2 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR and
                messages[1].text == case[2], tostring(messages[1] and messages[1].text))
            assert(string.find(messages[2].text, 'Usage: !party ', 1, true) == 1)
        end

        assert(#calls == 0, 'a usage error must not reach the world')
    end)
end)

describe('bring GM command', function()
    local calls, messages, caller, target, command

    before_each(function()
        calls = {}
        messages = {}
        caller = newPlayer(messages, 100, 'Caller')
        target = newPlayer({}, 200, 'Target Player')
        local names = { ['Target Player'] = target, Caller = caller }
        command = loadCommand('bring',
            {
                getPCInWorld = function(_self, name) return names[name] end,
                movePlayerToActor = function(_self, moved, destination)
                    calls[#calls + 1] = { moved = moved, destination = destination }
                end,
            })
    end)

    it('moves the named player to the caller', function()
        command.onTrigger(caller, 'Target Player')
        assert(#calls == 1 and calls[1].moved == target and calls[1].destination == caller)
        assert(#messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM and
            messages[1].text == 'Requested moving Target Player to Caller.',
            tostring(messages[1] and messages[1].text))
    end)

    it('refuses an unknown player and a missing name', function()
        command.onTrigger(caller, 'Nobody')
        command.onTrigger(caller, nil)
        assert(#calls == 0 and #messages == 3)
        assert(messages[1].text == 'Player "Nobody" is not connected in this world.')
        assert(messages[2].text == 'A player name is required.')
    end)

    it('refuses bringing the caller', function()
        command.onTrigger(caller, 'Caller')
        assert(#calls == 0 and #messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR and
            messages[1].text == 'You cannot bring yourself.')
    end)

    it('refuses while either player cannot take a position change', function()
        target.isReadyForPositionChange = function() return false end
        command.onTrigger(caller, 'Target Player')
        target.isReadyForPositionChange = function() return true end
        caller.isReadyForPositionChange = function() return false end
        command.onTrigger(caller, 'Target Player')
        assert(#calls == 0 and #messages == 2)
        assert(messages[1].channel == bahamut.messageType.SYSTEM_ERROR and
            messages[2].text == 'You are not ready to move. Retry shortly.')
        assert(messages[1].text == 'Target Player is not ready to move. Retry shortly.')
    end)

    it('refuses when the caller is in a duty or private area', function()
        caller.getPrivateArea = function() return { name = 'area' } end
        command.onTrigger(caller, 'Target Player')
        assert(#calls == 0 and #messages == 1)
        assert(messages[1].text == 'Leave the duty or private area first.')
    end)

    it('reads no content state from the target, whose handle has none', function()
        target.getContentGroupId = nil
        target.getPrivateArea = nil
        command.onTrigger(caller, 'Target Player')
        assert(#calls == 1 and calls[1].moved == target)
    end)
end)

-- A player on the roster: a handle that records the state changes requested of it.
local function newMember(actorId, name, options)
    options = options or {}
    local member = newPlayer(options.messages or {}, actorId, name)
    member.calls = {}
    member.dead = options.dead == true
    member.getContentState = function()
        return options.contentState or { contentGroupId = 0, zoneId = 1 }
    end
    member.isReadyForPositionChange = function() return options.ready ~= false end
    member.isAlive = function() return not member.dead end
    member.isDead = function() return member.dead end
    member.effects = options.effects or {}
    member.statusEffects = { getEffects = function() return member.effects end }
    for _, method in ipairs({ 'setHP', 'setMP', 'setTP', 'addStatusEffect', 'removeStatusEffect', 'raise' }) do
        member[method] = function(_self, ...)
            member.calls[#member.calls + 1] = { method = method, args = { ... } }
        end
    end

    return member
end

local function rosterEntry(member)
    return { actorId = member.actorId, name = member:getName(), isLocal = true }
end

local function assertLines(messages, expected)
    local actual = {}
    for index, message in ipairs(messages) do
        actual[index] = message.text
    end

    assert(table.concat(actual, '\n') == table.concat(expected, '\n'),
        'got:\n' .. table.concat(actual, '\n') .. '\nexpected:\n' .. table.concat(expected, '\n'))
end

local function clear(list)
    for index = #list, 1, -1 do
        list[index] = nil
    end
end

-- A caller who leads a party of a local member, a member on another process,
-- a member in content, one still zoning, and one in a private area.
local function newPartyFixture()
    local fixture = { messages = {}, moves = {}, zoneChanges = {}, teleports = {}, entrances = {} }
    fixture.caller = newMember(100, 'Caller', { messages = fixture.messages })
    fixture.caller.getGmLevel = function() return 5 end
    fixture.localMember = newMember(200, 'Local Member')
    fixture.busy = newMember(400, 'Busy Member', { contentState = { contentGroupId = 5, zoneId = 9 } })
    fixture.zoning = newMember(500, 'Zoning Member', { ready = false })
    fixture.private = newMember(600, 'Private Member',
        { contentState = { contentGroupId = 0, privateAreaName = 'area', zoneId = 9 } })
    fixture.roster =
    {
        members =
        {
            rosterEntry(fixture.caller),
            rosterEntry(fixture.localMember),
            { actorId = 300, isLocal = false },
            rosterEntry(fixture.busy),
            rosterEntry(fixture.zoning),
            rosterEntry(fixture.private),
        },
    }
    fixture.players =
    {
        Caller = fixture.caller,
        ['Local Member'] = fixture.localMember,
        ['Busy Member'] = fixture.busy,
        ['Zoning Member'] = fixture.zoning,
        ['Private Member'] = fixture.private,
    }
    for _, handle in pairs(fixture.players) do
        handle.getPartyRoster = function() return fixture.roster end
    end

    local zones = { ['limsa lominsa'] = 133, ambiguous = 0 }
    fixture.worldManager =
    {
        getPCInWorld = function(_self, name) return fixture.players[name] end,
        movePlayerToActor = function(_self, moved, destination)
            fixture.moves[#fixture.moves + 1] = { moved = moved, destination = destination }
        end,
        getZoneIdByName = function(_self, name) return zones[string.lower(name)] end,
        getArea = function(_self, zoneId) return zoneId == 133 and {} or nil end,
        getZoneEntranceId = function(_self, zoneId) return fixture.entrances[zoneId] end,
        changeZone = function(_self, ...)
            fixture.zoneChanges[#fixture.zoneChanges + 1] = { ... }
        end,
    }
    fixture.bahamutExtras =
    {
        spawn = { ANIM1 = 1 },
        teleport =
        {
            id = { LIMSA = 1 },
            destination = { [1] = { 1, 2, 3, 4, 133 } },
            to = function(member, destination)
                fixture.teleports[#fixture.teleports + 1] = { member = member, destination = destination }
            end,
        },
    }

    function fixture.load(name)
        return loadCommand(name, fixture.worldManager, fixture.bahamutExtras)
    end

    return fixture
end

local function assertAllErrors(messages)
    for _, message in ipairs(messages) do
        assert(message.channel == bahamut.messageType.SYSTEM_ERROR, message.text)
    end
end

describe('party roster helper', function()
    it('refuses a leader off this process and a leader without a party', function()
        local fixture = newPartyFixture()
        local command = fixture.load('bringparty')
        command.onTrigger(fixture.caller, 'Nobody')
        fixture.roster = nil
        command.onTrigger(fixture.caller, nil)
        fixture.roster = { members = { rosterEntry(fixture.caller) } }
        command.onTrigger(fixture.caller, '')
        assertLines(fixture.messages,
            { 'Nobody is not on this map process.', 'Caller is not in a party.', 'Caller is not in a party.' })
        assertAllErrors(fixture.messages)
        assert(#fixture.moves == 0)
    end)

    it('reads the named leader instead of the caller', function()
        local fixture = newPartyFixture()
        local leader = fixture.localMember
        leader.getPartyRoster = function()
            return { members = { rosterEntry(leader), rosterEntry(fixture.busy) } }
        end

        fixture.load('bringparty').onTrigger(fixture.caller, 'Local Member')
        assertLines(fixture.messages,
            {
                'Requested moving Local Member to Caller.',
                'Busy Member is in content or a private area.',
                'Requested 1 moves, refused 1.',
            })
    end)
end)

describe('bringparty GM command', function()
    it('moves each eligible member and reports each refusal in roster order', function()
        local fixture = newPartyFixture()
        fixture.load('bringparty').onTrigger(fixture.caller, nil)
        assert(#fixture.moves == 1 and fixture.moves[1].moved == fixture.localMember and
            fixture.moves[1].destination == fixture.caller)
        assertLines(fixture.messages,
            {
                'Requested moving Local Member to Caller.',
                '0x12C is not on this map process.',
                'Busy Member is in content or a private area.',
                'Zoning Member is not ready to move. Retry shortly.',
                'Private Member is in content or a private area.',
                'Requested 1 moves, refused 4.',
            })
        assert(fixture.messages[1].channel == bahamut.messageType.SYSTEM and
            fixture.messages[2].channel == bahamut.messageType.SYSTEM_ERROR and
            fixture.messages[6].channel == bahamut.messageType.SYSTEM)
    end)

    it('refuses the whole command while the caller is in a duty or not ready', function()
        local fixture = newPartyFixture()
        local command = fixture.load('bringparty')
        fixture.caller.getPrivateArea = function() return { name = 'area' } end
        command.onTrigger(fixture.caller, nil)
        fixture.caller.getPrivateArea = function() return nil end
        fixture.caller.isReadyForPositionChange = function() return false end
        command.onTrigger(fixture.caller, nil)
        assertLines(fixture.messages,
            { 'Leave the duty or private area first.', 'You are not ready to move. Retry shortly.' })
        assert(#fixture.moves == 0)
    end)
end)

describe('sendparty GM command', function()
    it('sends each eligible member, the caller included, to a player', function()
        local fixture = newPartyFixture()
        local destination = newMember(700, 'Dest Player')
        fixture.players['Dest Player'] = destination
        fixture.load('sendparty').onTrigger(fixture.caller, 'Caller | Dest Player')
        assert(#fixture.moves == 2 and fixture.moves[1].moved == fixture.caller and
            fixture.moves[2].moved == fixture.localMember and
            fixture.moves[1].destination == destination and fixture.moves[2].destination == destination)
        assertLines(fixture.messages,
            {
                'Requested moving Caller to Dest Player.',
                'Requested moving Local Member to Dest Player.',
                '0x12C is not on this map process.',
                'Busy Member is in content or a private area.',
                'Zoning Member is not ready to move. Retry shortly.',
                'Private Member is in content or a private area.',
                'Requested 2 moves, refused 4.',
            })
    end)

    it('skips a destination that is itself a member', function()
        local fixture = newPartyFixture()
        fixture.load('sendparty').onTrigger(fixture.caller, 'Caller | Local Member')
        assert(#fixture.moves == 1 and fixture.moves[1].moved == fixture.caller)
        assert(fixture.messages[2].text == 'Local Member is the destination.')
    end)

    it('refuses the whole command for a destination player in a duty', function()
        local fixture = newPartyFixture()
        fixture.load('sendparty').onTrigger(fixture.caller, 'Caller | Busy Member')
        assertLines(fixture.messages, { 'Busy Member is in content or a private area.' })
        assert(#fixture.moves == 0)
    end)

    it('refuses a move to a player while the caller is in a duty', function()
        local fixture = newPartyFixture()
        fixture.caller.getContentGroupId = function() return 3 end
        fixture.load('sendparty').onTrigger(fixture.caller, 'Caller | Local Member')
        assertLines(fixture.messages, { 'Leave the duty or private area first.' })
        assert(#fixture.moves == 0)
    end)

    it('sends members to a zone by name or number', function()
        local fixture = newPartyFixture()
        local command = fixture.load('sendparty')
        command.onTrigger(fixture.caller, 'Caller | Limsa Lominsa')
        assert(#fixture.zoneChanges == 2)
        assert(fixture.zoneChanges[1][1] == fixture.caller and fixture.zoneChanges[1][2] == nil and
            fixture.zoneChanges[1][9] == 133 and fixture.zoneChanges[2][1] == fixture.localMember)
        assert(fixture.messages[1].text == 'Requested moving Caller to zone 133.')

        clear(fixture.zoneChanges)
        fixture.entrances[133] = 7
        command.onTrigger(fixture.caller, 'Caller | 133')
        assert(#fixture.zoneChanges == 2 and fixture.zoneChanges[2][2] == 7 and fixture.zoneChanges[2][3] == nil)
    end)

    it('sends members to a shortcut as zone does, on each member', function()
        local fixture = newPartyFixture()
        fixture.load('sendparty').onTrigger(fixture.caller, 'Caller | to:Limsa')
        assert(#fixture.teleports == 2 and fixture.teleports[1].member == fixture.caller and
            fixture.teleports[2].member == fixture.localMember and fixture.teleports[2].destination == 1)
        assert(fixture.messages[2].text == 'Requested moving Local Member to to:Limsa.')
    end)

    it('refuses an unknown destination before moving anyone', function()
        local fixture = newPartyFixture()
        local command = fixture.load('sendparty')
        command.onTrigger(fixture.caller, 'Caller | Nowhere')
        command.onTrigger(fixture.caller, 'Caller | ambiguous')
        command.onTrigger(fixture.caller, 'Caller | to:nowhere')
        assertLines(fixture.messages,
            {
                'Destination "Nowhere" is not a shortcut, player or zone.',
                'Destination "ambiguous" is not a shortcut, player or zone.',
                'Unknown location "nowhere". Use !zone locations to list them.',
            })
        assert(#fixture.zoneChanges == 0 and #fixture.teleports == 0 and #fixture.moves == 0)
    end)

    it('refuses a malformed argument with the usage line', function()
        local fixture = newPartyFixture()
        local command = fixture.load('sendparty')
        local cases =
        {
            { nil,               'A leader and a destination are required.' },
            { 'Caller Limsa',    'Separate the leader and destination with exactly one "|".' },
            { 'Caller | a | b',  'Separate the leader and destination with exactly one "|".' },
            { 'Caller | ',       'Leader and destination must be plain printable ASCII text.' },
            { '| Limsa',         'Leader and destination must be plain printable ASCII text.' },
            { 'Caller | Zone\1', 'Leader and destination must be plain printable ASCII text.' },
        }
        for _, case in ipairs(cases) do
            clear(fixture.messages)
            command.onTrigger(fixture.caller, case[1])
            assert(#fixture.messages == 2 and fixture.messages[1].text == case[2], tostring(case[1]))
            assert(string.find(fixture.messages[2].text, 'Usage: !sendparty ', 1, true) == 1)
        end

        assert(#fixture.moves == 0 and #fixture.zoneChanges == 0)
    end)
end)

describe('partystate GM command', function()
    local fixture, command

    before_each(function()
        fixture = newPartyFixture()
        command = fixture.load('partystate')
        fixture.localMember.dead = false
        fixture.zoning.dead = true
    end)

    local function appliedCalls()
        local applied = {}
        for _, member in ipairs({ fixture.caller, fixture.localMember, fixture.busy, fixture.zoning, fixture.private }) do
            applied[member:getName()] = member.calls
        end

        return applied
    end

    it('sets hp, mp and tp on each living member and refuses the rest', function()
        for _, verb in ipairs({ { 'hp', 'setHP', 'HP' }, { 'mp', 'setMP', 'MP' }, { 'tp', 'setTP', 'TP' } }) do
            clear(fixture.messages)
            for _, calls in pairs(appliedCalls()) do
                clear(calls)
            end

            command.onTrigger(fixture.caller, verb[1] .. ' 250')
            local applied = appliedCalls()
            for _, name in ipairs({ 'Caller', 'Local Member', 'Busy Member', 'Private Member' }) do
                assert(#applied[name] == 1 and applied[name][1].method == verb[2] and applied[name][1].args[1] == 250,
                    verb[1] .. ' ' .. name)
            end

            assert(#applied['Zoning Member'] == 0, 'a dead member is refused')
            assertLines(fixture.messages,
                {
                    string.format("Requested Caller's %s set to 250.", verb[3]),
                    string.format("Requested Local Member's %s set to 250.", verb[3]),
                    '0x12C is not on this map process.',
                    string.format("Requested Busy Member's %s set to 250.", verb[3]),
                    'Zoning Member is currently dead.',
                    string.format("Requested Private Member's %s set to 250.", verb[3]),
                    'Requested 4, refused 2.',
                })
        end
    end)

    it('accepts a pool value at the 32-bit limit', function()
        command.onTrigger(fixture.caller, 'hp 4294967295')
        local applied = appliedCalls()
        assert(#applied['Local Member'] == 1 and applied['Local Member'][1].args[1] == 4294967295)
        assert(fixture.messages[2].text == "Requested Local Member's HP set to 4294967295.",
            fixture.messages[2].text)
    end)

    it('adds an effect with the fields of addeffect to each member', function()
        command.onTrigger(fixture.caller, 'effect 223165 100 240 2 3')
        local applied = appliedCalls()
        assert(#applied['Local Member'] == 1 and applied['Local Member'][1].method == 'addStatusEffect')
        local args = applied['Local Member'][1].args
        assert(args[1] == 223165 and args[2] == 2 and args[3] == 100 and args[4] == 240 and args[5] == 3)
        assert(#applied['Zoning Member'] == 1, 'effect does not refuse a dead member')
        assert(fixture.messages[2].text == 'Requested effect 223165 on Local Member.')
        assert(fixture.messages[7].text == 'Requested 5, refused 1.')
    end)

    it('refuses an effect a member with no free status effect slot does not hold', function()
        local held = {}
        for slot = 1, 20 do
            held[slot] = { id = 223000 + slot }
        end

        fixture.localMember.effects = held
        command.onTrigger(fixture.caller, 'effect 223165 100 240 2 3')
        assertLines(fixture.messages,
            {
                'Requested effect 223165 on Caller.',
                'Local Member has no free status effect slot.',
                '0x12C is not on this map process.',
                'Requested effect 223165 on Busy Member.',
                'Requested effect 223165 on Zoning Member.',
                'Requested effect 223165 on Private Member.',
                'Requested 4, refused 2.',
            })
        assert(#appliedCalls()['Local Member'] == 0)

        clear(fixture.messages)
        command.onTrigger(fixture.caller, 'effect 223005')
        assert(#appliedCalls()['Local Member'] == 1, 'a held effect is replaced in place')
        assert(fixture.messages[2].text == 'Requested effect 223005 on Local Member.')

        held[20] = nil
        clear(fixture.messages)
        command.onTrigger(fixture.caller, 'effect 223165')
        assert(#appliedCalls()['Local Member'] == 2, 'one free slot is enough')
    end)

    it('removes an effect from each member and takes the leader after the values', function()
        fixture.localMember.getPartyRoster = function()
            return { members = { rosterEntry(fixture.localMember), rosterEntry(fixture.busy) } }
        end

        command.onTrigger(fixture.caller, 'deleffect 223165 Local Member')
        local applied = appliedCalls()
        assert(#applied['Local Member'] == 1 and applied['Local Member'][1].method == 'removeStatusEffect' and
            applied['Local Member'][1].args[1] == 223165)
        assert(#applied['Busy Member'] == 1 and #applied['Caller'] == 0)
        assertLines(fixture.messages,
            {
                'Requested removing effect 223165 from Local Member.',
                'Requested removing effect 223165 from Busy Member.',
                'Requested 2, refused 0.',
            })
    end)

    it('raises only the members who are dead', function()
        command.onTrigger(fixture.caller, 'raise')
        local applied = appliedCalls()
        assert(#applied['Zoning Member'] == 1 and applied['Zoning Member'][1].method == 'raise')
        assert(#applied['Local Member'] == 0 and #applied['Caller'] == 0)
        assertLines(fixture.messages,
            {
                'Caller is not dead.',
                'Local Member is not dead.',
                '0x12C is not on this map process.',
                'Busy Member is not dead.',
                'Requested a raise for Zoning Member.',
                'Private Member is not dead.',
                'Requested 1, refused 5.',
            })
    end)

    it('validates the whole request before changing anyone', function()
        local cases =
        {
            { '',                        'A party state verb is required.' },
            { 'heal 5',                  'Unknown party state verb "heal".' },
            { 'hp',                      'HP must be a whole number of at least 0.' },
            { 'hp -1',                   'HP must be a whole number of at least 0 (got "-1").' },
            { 'mp 1.5',                  'MP must be a whole number of at least 0 (got "1.5").' },
            { 'tp many',                 'TP must be a whole number of at least 0 (got "many").' },
            { 'hp 4294967296',           'HP must be a whole number from 0 to 4294967295 (got "4294967296").' },
            { 'mp 1e10',                 'MP must be a whole number from 0 to 4294967295 (got "1e10").' },
            { 'tp 99999999999',          'TP must be a whole number from 0 to 4294967295 (got "99999999999").' },
            { 'effect',                  'An effect id is required.' },
            { 'effect 5',                'Effect fields are out of range. Effect must be 200000 to 265535, power 0 to 9007199254740991, duration and tick 0 to 4294967295, and tier 0 to 255.' },
            { 'effect 223165 1 2 3 4 5', 'Too many values. An effect takes at most 5 fields: effect, power, duration, tier, and tick.' },
            { 'effect 223165 0 0 256',   'Effect fields are out of range. Effect must be 200000 to 265535, power 0 to 9007199254740991, duration and tick 0 to 4294967295, and tier 0 to 255.' },
            { 'deleffect',               'An effect id is required.' },
            { 'deleffect abc',           'Effect must be a whole number from 200000 to 265535 (got "abc").' },
        }
        for _, case in ipairs(cases) do
            clear(fixture.messages)
            command.onTrigger(fixture.caller, case[1])
            assert(#fixture.messages == 2 and fixture.messages[1].text == case[2],
                case[1] .. ': ' .. tostring(fixture.messages[1] and fixture.messages[1].text))
            assert(string.find(fixture.messages[2].text, 'Usage: !partystate ', 1, true) == 1)
            for name, calls in pairs(appliedCalls()) do
                assert(calls == nil or #calls == 0, case[1] .. ' wrote to ' .. name)
            end
        end
    end)
end)

describe('party form GM command', function()
    local calls, messages, caller, command

    before_each(function()
        calls = {}
        messages = {}
        caller = newPlayer(messages, 100, 'Caller')
        caller.getGmLevel = function() return 4 end
        command = loadCommand('party',
            {
                requestWorldPartyInvite = function(_self, ...) calls[#calls + 1] = { ... } end,
            })
    end)

    it('requests an invite for each member as the caller and says they still must accept', function()
        command.onTrigger(caller, 'form Caller | Member One | Member Two')
        assert(#calls == 2 and calls[1][1] == caller and calls[1][2] == 'Member One' and
            calls[2][1] == caller and calls[2][2] == 'Member Two')
        assertLines(messages,
            {
                'Requested a party invite to Member One.',
                'Requested a party invite to Member Two.',
                'Requested 2 invites. Each member must still accept.',
            })
        for _, message in ipairs(messages) do
            assert(message.channel == bahamut.messageType.SYSTEM and not string.find(message.text, 'formed', 1, true))
        end
    end)

    it('refuses a caller below GM level 4 before any request', function()
        caller.getGmLevel = function() return 3 end
        command.onTrigger(caller, 'form Caller | Member One')
        assertLines(messages, { 'form needs GM level 4.' })
        assertAllErrors(messages)
        assert(#calls == 0)
    end)

    it('refuses another leader and an empty name', function()
        for _, case in ipairs(
            {
                { 'form Someone Else | Member One', 'Invites are sent as you, so the leader must be Caller.' },
                { 'form Caller | Member One | ',    'A leader or member name is empty. Separate names with "|".' },
                { 'form Caller |  | Member One',    'A leader or member name is empty. Separate names with "|".' },
                { 'form Caller',                    'A leader and at least one member are required.' },
                { 'form',                           'A leader and at least one member are required.' },
            }) do
            clear(messages)
            command.onTrigger(caller, case[1])
            assert(messages[1].text == case[2], case[1] .. ': ' .. tostring(messages[1].text))
            assert(messages[1].channel == bahamut.messageType.SYSTEM_ERROR)
        end

        assert(#calls == 0, 'a refusal must not reach the world')
    end)
end)
