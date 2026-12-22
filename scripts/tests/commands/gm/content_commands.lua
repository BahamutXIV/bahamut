-----------------------------------
-- Spec: GM Content Status Commands
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/actor_id.lua')

local function loadCommand(name, bahamutFields, worldManager)
    local env = {}
    for _, global in ipairs({ 'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next', 'math', 'string', 'table', 'assert' }) do
        env[global] = _G[global]
    end

    env.bahamut = { messageType = bahamut.messageType }
    for key, value in pairs(bahamutFields or {}) do
        env.bahamut[key] = value
    end

    env._G                = env
    env.getWorldManager   = function() return worldManager end
    local gmCommandsChunk = assert(loadfile('scripts/globals/gm_commands.lua'))
    setfenv(gmCommandsChunk, env)
    gmCommandsChunk()
    local chunk = assert(loadfile('scripts/commands/gm/' .. name .. '.lua'))
    setfenv(chunk, env)
    return chunk(), env
end

local function newPlayer(messages, options)
    options = options or {}
    local player =
    {
        actorId = options.actorId or 100,
        getName = function() return options.name or 'Caller' end,
        getZoneId = function() return options.zoneId or 166 end,
        getContentGroupId = function() return options.groupId or 0 end,
        getPrivateArea = function() return options.privateArea end,
        getGuildleveDirector = function() return options.guildleveDirector end,
        getDirector = function(_self, path) return options.directors and options.directors[path] end,
        getZone = function() return options.zone end,
        getID = function() return options.actorId or 100 end,
        getGmLevel = function() return options.gmLevel or 0 end,
        -- A party participant's session holds no content area of its own.
        ownsContentArea = function() return not options.participant end,
        sendMessage = function(_self, channel, sender, text)
            messages[#messages + 1] = { channel = channel, sender = sender, text = text }
        end,
    }
    return player
end

describe('checkinstance GM command', function()
    local messages, caller, command

    local catalog =
    {
        instance = { entries = { ['tutorial-gridania'] = { contentName = 'SimpleContent30010', directorPath = 'Quest/QuestDirectorMan0g001' } } },
        instanceRaid = { defs = {} },
        itKillsWithFire = { getHeldQuest = function() return nil end },
    }

    before_each(function()
        messages = {}
        command = loadCommand('checkinstance', catalog)
    end)

    local function newContentCaller(roster)
        local area =
        {
            runId = roster.areaRunId or 0,
            getMobs = function() return roster.mobs end,
        }
        return newPlayer(messages,
            {
                groupId = 12345,
                privateArea = { name = 'SimpleContent30010', type = 1 },
                directors = { ['Quest/QuestDirectorMan0g001'] = { actorId = 0xA0F00123, contentAreaId = 4, runId = 9 } },
                zone = { getContentArea = function(_self, areaId) return areaId == 4 and area or nil end },
            })
    end

    it('reports the group, private area, director, run from the director and mob count', function()
        caller = newContentCaller({ mobs = { 1, 2, 3 } })
        command.onTrigger(caller)
        assert(#messages == 2 and messages[1].channel == bahamut.messageType.SYSTEM and
            messages[1].sender == '[checkinstance] ')
        assert(messages[1].text == 'Caller: content group 12345, private area SimpleContent30010 (type 1), zone 166.',
            messages[1].text)
        assert(messages[2].text == 'Director 0xA0F00123, run 9, 3 hostile mobs.', messages[2].text)
    end)

    it('says so outside content', function()
        caller = newPlayer(messages)
        command.onTrigger(caller)
        assert(#messages == 1 and messages[1].text == 'Caller is not in content (zone 166).', messages[1].text)
    end)

    it('says when no director is found for the content', function()
        caller = newPlayer(messages, { groupId = 7, privateArea = { name = 'QuestSpawned', type = 0 } })
        command.onTrigger(caller)
        assert(#messages == 2 and messages[2].text == 'No director was found for this content.', messages[2].text)
    end)

    -- A world-player handle that reports state from getContentState.
    local function newOther(state)
        return { actorId = 7, getName = function() return 'Limsa Test' end, getContentState = function() return state end }
    end

    it('reports another player from their content state without the roster', function()
        local other = newOther(
            {
                contentGroupId = 4242,
                privateAreaName = 'SimpleContent30010',
                privateAreaType = 1,
                zoneId = 193,
                contentAreaId = 4,
                directorActorId = 0xA0F00456,
                directorPath = 'Quest/QuestDirectorMan0g001',
                directorRunId = 11,
            })
        local named = loadCommand('checkinstance', catalog, { getPCInWorld = function(_self, name) return name == 'Limsa Test' and other or nil end })
        caller = newContentCaller({ mobs = { 1, 2, 3 } })

        named.onTrigger(caller, 'Limsa Test')

        assert(#messages == 2 and messages[1].channel == bahamut.messageType.SYSTEM, 'a named report is two lines')
        assert(messages[1].text == 'Limsa Test: content group 4242, private area SimpleContent30010 (type 1), zone 193.',
            messages[1].text)
        assert(messages[2].text == 'Director 0xA0F00456, Quest/QuestDirectorMan0g001, run 11.', messages[2].text)
    end)

    it('says another player is outside content, or has no director', function()
        local state = { zoneId = 166 }
        local other = newOther(state)
        local named = loadCommand('checkinstance', catalog, { getPCInWorld = function() return other end })
        caller = newContentCaller({ mobs = {} })

        named.onTrigger(caller, 'Limsa Test')
        state.contentGroupId, state.privateAreaName, state.privateAreaType = 7, 'QuestSpawned', 0
        named.onTrigger(caller, 'Limsa Test')

        assert(#messages == 3, 'one line outside content, two lines inside it')
        assert(messages[1].text == 'Limsa Test is not in content (zone 166).', messages[1].text)
        assert(messages[2].text == 'Limsa Test: content group 7, private area QuestSpawned (type 0), zone 166.',
            messages[2].text)
        assert(messages[3].text == 'No director was found for this content.', messages[3].text)
    end)

    it('refuses a player who is not on this map process as a state refusal', function()
        local named = loadCommand('checkinstance', catalog, { getPCInWorld = function() return nil end })
        caller = newContentCaller({ mobs = {} })

        named.onTrigger(caller, 'Nobody Here')

        assert(#messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR and
            messages[1].text == 'Nobody Here is not on this map process.', messages[1].text)
    end)

    it('keeps the caller report when the caller names themself', function()
        caller = newContentCaller({ mobs = { 1, 2, 3 } })
        local named = loadCommand('checkinstance', catalog, { getPCInWorld = function() return caller end })

        named.onTrigger(caller, 'Caller')

        assert(#messages == 2 and messages[2].text == 'Director 0xA0F00123, run 9, 3 hostile mobs.', messages[2].text)
    end)
end)

describe('instance status', function()
    local messages, command

    before_each(function()
        messages = {}
        command = loadCommand('instance',
            {
                actorId = bahamut.actorId,
                instance =
                {
                    entries = { ['tutorial-limsa'] = {}, ['tutorial-gridania'] = {} },
                    outcomes =
                    {
                        SimpleContent30010 = { winSignal = 'battleComplete' },
                        SimpleContentArc20001 = { winSignal = 'arc200InvadersDefeated', canFail = true },
                    },
                },
            })
    end)

    it('names the catalog entries outside a private area', function()
        command.onTrigger(newPlayer(messages), 'status')
        assert(#messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM and
            messages[1].sender == '[instance] ')
        assert(messages[1].text == 'Not inside a private area. Catalog entries: tutorial-gridania, tutorial-limsa.',
            messages[1].text)
    end)

    it('reports which forced outcomes the private area allows', function()
        for _, case in ipairs(
            {
                { 'SimpleContent30010',    'forced win allowed, forced fail not allowed' },
                { 'SimpleContentArc20001', 'forced win allowed, forced fail allowed' },
                { 'PrivateAreaMasterPast', 'forced win not allowed, forced fail not allowed' },
            }) do
            messages = {}
            command.onTrigger(newPlayer(messages, { privateArea = { name = case[1], type = 1 } }), 'STATUS')
            assert(messages[1].text == string.format('Private area %s (type 1): %s.', case[1], case[2]),
                messages[1].text)
        end
    end)

    it('leaves a name with a type to the private-area form', function()
        local warps = {}
        local warping = loadCommand('instance', { actorId = bahamut.actorId, instance = { entries = {}, outcomes = {} } },
            {
                warpToPrivateArea = function(_self, _player, name, areaType)
                    warps[#warps + 1] = { name, areaType }
                end,
            })
        warping.onTrigger(newPlayer(messages), 'status', 1)
        assert(#messages == 0 and #warps == 1 and warps[1][1] == 'status' and warps[1][2] == 1)
    end)
end)

describe('raid list and status', function()
    local messages, command

    before_each(function()
        messages = {}
        command = loadCommand('raid',
            {
                instanceRaid = { defs = { ifrit_hard = { partySize = 8 }, ifrit_extreme = { partySize = 8 }, garuda_hard = { partySize = 8 } } },
                itKillsWithFire = { maxPartySize = 4 },
            })
    end)

    it('names an unknown or missing key rather than raising', function()
        command.onTrigger(newPlayer(messages), 'status_extra')
        command.onTrigger(newPlayer(messages), nil)
        assert(#messages == 4 and messages[1].text == 'Unknown raid key "status_extra".', messages[1].text)
        assert(messages[3].text == 'A raid key is required.', messages[3].text)
    end)

    it('lists the keys the command accepts', function()
        command.onTrigger(newPlayer(messages), 'list')
        assert(#messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM)
        assert(messages[1].text == 'Raid keys: garuda_hard, ifrit_extreme, ifrit_hard, ifrit_normal.', messages[1].text)
    end)

    it('reports the content state and the party entering beside the caller', function()
        local sizes = {}
        local caller = newPlayer(messages)
        caller.getPartyEntrants = function(_self, size)
            sizes[#sizes + 1] = size
            return { { actorId = 0x2B4 }, { actorId = 0x2B5 } }
        end

        command.onTrigger(caller, 'status')
        assert(sizes[1] == 8, 'status should ask with the largest raid party size')
        assert(#messages == 2 and messages[1].text == 'Not in content.', messages[1].text)
        assert(messages[2].text == 'Party members entering beside you at party size 8 (2): 0x2B4, 0x2B5.', messages[2].text)
    end)

    it('reports the refusal and a solo caller in content', function()
        local caller = newPlayer(messages, { groupId = 31, privateArea = { name = 'instanceRaidNormalIfrit', type = 1 } })
        caller.getPartyEntrants = function() return nil, 'memberNotReady', 0x2B4 end
        command.onTrigger(caller, 'status')
        caller.getPartyEntrants = function() return {} end
        command.onTrigger(caller, 'Status')
        assert(#messages == 4 and messages[1].channel == bahamut.messageType.SYSTEM)
        assert(messages[1].text == 'In content: group 31, private area instanceRaidNormalIfrit.', messages[1].text)
        assert(messages[2].channel == bahamut.messageType.SYSTEM_ERROR and
            messages[2].text == 'The party cannot enter: memberNotReady (member 0x2B4).', messages[2].text)
        assert(messages[4].text == 'No party members would enter beside you.', messages[4].text)
    end)
end)

describe('director GM command', function()
    local messages, command, caller

    it('finds the Lesser Ifrit director through the held quest', function()
        local found = {}
        local _, env = loadCommand('director',
            {
                instance = { entries = {} },
                instanceRaid = { defs = {} },
                itKillsWithFire =
                {
                    getHeldQuest = function()
                        return { contentAreas = { ifrit = { content = 'SimpleContentGcLesserIfrit', director = 'InstanceRaid/InstanceRaidLesserIfrit' } } }
                    end,
                },
            })
        local director = {}
        found.director = env.bahamut.gmCommands.contentDirector(newPlayer({},
            {
                privateArea = { name = 'SimpleContentGcLesserIfrit', type = 1 },
                directors = { ['InstanceRaid/InstanceRaidLesserIfrit'] = director },
            }))
        assert(found.director == director)
    end)

    before_each(function()
        messages = {}
        command = loadCommand('director',
            {
                instance = { entries = { ['tutorial-gridania'] = { contentName = 'SimpleContent30010', directorPath = 'Quest/QuestDirectorMan0g001' } } },
                instanceRaid = { defs = {} },
                itKillsWithFire =
                {
                    getHeldQuest = function()
                        return { contentAreas = { ifrit = { content = 'SimpleContentGcLesserIfrit', director = 'InstanceRaid/InstanceRaidLesserIfrit' } } }
                    end,
                },
            })
        caller = newPlayer(messages,
            {
                privateArea = { name = 'SimpleContent30010', type = 1 },
                directors =
                {
                    ['Quest/QuestDirectorMan0g001'] = { actorId = 0xA0F00123, runId = 9 },
                    ['Guildleve/Other'] = { actorId = 0xA0F00200, runId = 0, guildleveId = 10000 },
                },
            })
    end)

    it('reports a director by script path', function()
        command.onTrigger(caller, 'status Guildleve/Other')
        assert(#messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM and
            messages[1].sender == '[director] ')
        assert(messages[1].text == 'Director Guildleve/Other: actor id 0xA0F00200, no run registered, guildleve 10000.',
            messages[1].text)
    end)

    it('reports the content director of the caller without a path', function()
        command.onTrigger(caller, 'STATUS')
        assert(messages[1].text == 'Director (content): actor id 0xA0F00123, run 9.', messages[1].text)
    end)

    it('prefers the owned guildleve director', function()
        caller.getGuildleveDirector = function() return { actorId = 0xA0F00300, runId = 4, guildleveId = 20 } end
        command.onTrigger(caller, 'status')
        assert(messages[1].text == 'Director (content): actor id 0xA0F00300, run 4, guildleve 20.', messages[1].text)
    end)

    it('refuses an unknown path and content without a director', function()
        command.onTrigger(caller, 'status Missing/Path')
        command.onTrigger(newPlayer(messages), 'status')
        assert(#messages == 2 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1].text == 'No director with path "Missing/Path" is attached to you.', messages[1].text)
        assert(messages[2].text == 'No content director was found for you. Give a director path.', messages[2].text)
    end)

    it('refuses a missing verb and a set verb, which no content declares a field for', function()
        command.onTrigger(caller, nil)
        command.onTrigger(caller, 'set stage 3')
        assert(#messages == 4 and messages[1].text == 'A director verb is required.' and
            messages[3].text == 'Unknown director verb "set".')
        assert(messages[2].text == 'Usage: !director status [path] | signal <name>', messages[2].text)
        assert(messages[4].text == messages[2].text)
    end)
end)

-- Content with a declared win: an instance row, a raid whose clear is keyed
-- by its owner, the Lesser Ifrit route and a row that declares nothing.
local function loadContentCatalog(name, sent)
    local command, env = loadCommand(name,
        {
            actorId = bahamut.actorId,
            instance =
            {
                entries = {},
                outcomes =
                {
                    SimpleContent30010 = { winSignal = 'battleComplete' },
                    SimpleContentArc20001 = { winSignal = 'arc200InvadersDefeated', canFail = true },
                    SimpleContentGcLesserIfrit = { winSignal = 'itKillsWithFireIfritDefeated', canFail = true },
                },
            },
            instanceRaid =
            {
                defs = { garuda_hard = { areaName = 'instanceRaidNormalGaruda' } },
                outcome = function(key)
                    return { winSignal = function(owner) return string.format('instanceRaid:clear:%s:%d:3', key, owner:getID()) end }
                end,
            },
            itKillsWithFire =
            {
                getHeldQuest = function()
                    return { contentAreas = { ifrit = { content = 'SimpleContentGcLesserIfrit' } } }
                end,
            },
        })
    env.sendSignal = function(signalName) sent[#sent + 1] = signalName end
    return command, env
end

describe('director signal', function()
    local messages, sent, command

    before_each(function()
        messages, sent = {}, {}
        command = loadContentCatalog('director', sent)
    end)

    local function inArea(name, options)
        options = options or {}
        options.gmLevel = options.gmLevel or 4
        options.privateArea = { name = name, type = 1 }
        return newPlayer(messages, options)
    end

    it('needs GM level 4 and sends nothing below it', function()
        command.onTrigger(inArea('SimpleContentArc20001', { gmLevel = 3 }), 'signal win')
        assert(#sent == 0 and #messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1].text == 'signal needs GM level 4.', messages[1].text)

        command.onTrigger(inArea('SimpleContentArc20001'), 'signal win')
        assert(#sent == 1)
    end)

    it('sends the instance row win signal and says it requested it', function()
        command.onTrigger(inArea('SimpleContentArc20001'), 'signal WIN')
        assert(#sent == 1 and sent[1] == 'arc200InvadersDefeated', tostring(sent[1]))
        assert(#messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM and messages[1].sender == '[director] ')
        assert(messages[1].text == "Requested signal 'win' for SimpleContentArc20001.", messages[1].text)
    end)

    it('sends the raid owner serial clear signal', function()
        command.onTrigger(inArea('instanceRaidNormalGaruda', { actorId = 0x2B4 }), 'signal win')
        assert(#sent == 1 and sent[1] == 'instanceRaid:clear:garuda_hard:692:3', tostring(sent[1]))
        assert(messages[1].text == "Requested signal 'win' for instanceRaidNormalGaruda.", messages[1].text)
    end)

    it('sends the fixed win signal of the Lesser Ifrit route', function()
        command.onTrigger(inArea('SimpleContentGcLesserIfrit'), 'signal win')
        assert(#sent == 1 and sent[1] == 'itKillsWithFireIfritDefeated', tostring(sent[1]))
    end)

    it('refuses a participant, whose raid signal name is the owner own', function()
        command.onTrigger(inArea('instanceRaidNormalGaruda', { participant = true }), 'signal win')
        command.onTrigger(inArea('SimpleContentArc20001', { participant = true }), 'signal win')
        assert(#sent == 0 and #messages == 2 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1].text == "Only the run's owner can signal it.", messages[1].text)
    end)

    it('answers content that declares nothing, and an undeclared name with the declared ones', function()
        command.onTrigger(inArea('PrivateAreaMasterPast'), 'signal win')
        command.onTrigger(inArea('SimpleContentArc20001'), 'signal battleComplete')
        assert(#sent == 0 and #messages == 2)
        assert(messages[1].text == "Content 'PrivateAreaMasterPast' has no test surface.", messages[1].text)
        assert(messages[2].text == "Content 'SimpleContentArc20001' declares no signal 'battleComplete'. Declared: win.",
            messages[2].text)
    end)

    it('refuses outside content and a missing name as usage', function()
        command.onTrigger(newPlayer(messages, { gmLevel = 4 }), 'signal win')
        command.onTrigger(inArea('SimpleContentArc20001'), 'signal')
        assert(#sent == 0 and #messages == 3)
        assert(messages[1].text == 'The caller is not inside content.', messages[1].text)
        assert(messages[2].text == 'A signal name is required.' and messages[3].text:find('^Usage: !director'))
    end)
end)

describe('instance reset', function()
    local messages, finished, command, zone

    before_each(function()
        messages, finished = {}, { failed = 0, finished = 0 }
        zone =
        {
            contentFailed = function() finished.failed = finished.failed + 1 end,
            contentFinished = function() finished.finished = finished.finished + 1 end,
        }
        command = loadContentCatalog('instance', {})
    end)

    local function inArea(name, options)
        options = options or {}
        options.gmLevel = options.gmLevel or 4
        options.zone = zone
        if name ~= nil then
            options.privateArea = { name = name, type = 1 }
        end

        return newPlayer(messages, options)
    end

    it('needs GM level 4 and aborts nothing below it', function()
        command.onTrigger(inArea('SimpleContentArc20001', { gmLevel = 3 }), 'reset')
        assert(finished.failed == 0 and #messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1].text == 'reset needs GM level 4.', messages[1].text)
    end)

    it('aborts an abortable row through contentFailed and never finishes it', function()
        command.onTrigger(inArea('SimpleContentArc20001'), 'RESET')
        assert(finished.failed == 1 and finished.finished == 0)
        assert(#messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM and messages[1].sender == '[instance] ')
        assert(messages[1].text == 'Requested an abort of SimpleContentArc20001.', messages[1].text)
    end)

    it('refuses a row without canFail and a caller outside content', function()
        command.onTrigger(inArea('SimpleContent30010'), 'reset')
        command.onTrigger(inArea('PrivateAreaMasterPast'), 'reset')
        command.onTrigger(inArea(nil), 'reset')
        assert(finished.failed == 0 and finished.finished == 0 and #messages == 3)
        assert(messages[1].channel == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1].text == "Content 'SimpleContent30010' has no abort path.", messages[1].text)
        assert(messages[2].text == "Content 'PrivateAreaMasterPast' has no abort path.", messages[2].text)
        assert(messages[3].text == 'The caller is not inside content.', messages[3].text)
    end)

    it('refuses a participant before the abort, which would fail the whole dispatch', function()
        command.onTrigger(inArea('SimpleContentArc20001', { participant = true }), 'reset')
        assert(finished.failed == 0 and #messages == 1)
        assert(messages[1].text == "Only the run's owner can reset it.", messages[1].text)
    end)

    it('does not take a private-area type', function()
        command.onTrigger(inArea('SimpleContentArc20001'), 'reset', 1)
        assert(finished.failed == 0 and #messages == 2 and messages[1].text == 'An instance reset does not take a private-area type.')
    end)
end)

describe('raid reset', function()
    local messages, finished, command, zone

    before_each(function()
        messages, finished = {}, { failed = 0, finished = 0 }
        zone =
        {
            contentFailed = function() finished.failed = finished.failed + 1 end,
            contentFinished = function() finished.finished = finished.finished + 1 end,
        }
        command = loadContentCatalog('raid', {})
    end)

    local function inArea(name, options)
        options = options or {}
        options.gmLevel = options.gmLevel or 4
        options.zone = zone
        if name ~= nil then
            options.privateArea = { name = name, type = 1 }
        end

        return newPlayer(messages, options)
    end

    it('needs GM level 4 and aborts nothing below it', function()
        command.onTrigger(inArea('instanceRaidNormalGaruda', { gmLevel = 3 }), 'reset')
        assert(finished.failed == 0 and #messages == 1 and messages[1].text == 'reset needs GM level 4.', messages[1].text)
    end)

    it('aborts an owner raid run, a catalog raid and the Lesser Ifrit route, never finishing it', function()
        command.onTrigger(inArea('instanceRaidNormalGaruda'), 'reset')
        command.onTrigger(inArea('SimpleContentGcLesserIfrit'), 'RESET')
        assert(finished.failed == 2 and finished.finished == 0 and #messages == 2)
        assert(messages[1].channel == bahamut.messageType.SYSTEM and messages[1].sender == '[raid] ')
        assert(messages[1].text == 'Requested an abort of instanceRaidNormalGaruda.', messages[1].text)
        assert(messages[2].text == 'Requested an abort of SimpleContentGcLesserIfrit.', messages[2].text)
    end)

    it('refuses a participant, who owns no area for the abort to end', function()
        command.onTrigger(inArea('instanceRaidNormalGaruda', { participant = true }), 'reset')
        assert(finished.failed == 0 and #messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1].text == "Only the run's owner can reset it.", messages[1].text)
    end)

    it('refuses a private area that is not a raid and a caller outside content', function()
        command.onTrigger(inArea('SimpleContentArc20001'), 'reset')
        command.onTrigger(inArea(nil), 'reset')
        assert(finished.failed == 0 and #messages == 2)
        assert(messages[1].text == "Content 'SimpleContentArc20001' is not a raid.", messages[1].text)
        assert(messages[2].text == 'The caller is not inside content.', messages[2].text)
    end)

    it('names the unregistered quest when a held Lesser Ifrit quest hides its route', function()
        local unregisteredCommand, env = loadContentCatalog('raid', {})
        env.bahamut.itKillsWithFire.getHeldQuest = function()
            return nil, { getQuestId = function() return 110100 end }
        end

        unregisteredCommand.onTrigger(inArea('SimpleContentGcLesserIfrit'), 'reset')
        assert(finished.failed == 0 and #messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1].text == "Content 'SimpleContentGcLesserIfrit' could not be matched to a raid. " ..
            'Quest 110100 is not registered; fix it and run !reloadquest 110100 first.', messages[1].text)
    end)
end)

-- A failed !reloadquest unregisters the quest, so Quest.getByQuestId returns nil.
describe('raid entry with an unregistered It Kills with Fire quest', function()
    local messages, player

    local refusal = 'It Kills with Fire could not be set up: ' ..
        'Quest 110100 is not registered; fix it and run !reloadquest 110100 first.'

    local function loadUnregistered(name)
        local command, env = loadCommand(name,
            {
                grandCompany = { MAELSTROM = 1, TWIN_ADDER = 2, IMMORTAL_FLAMES = 3 },
                instanceRaid = { defs = {} },
                itKillsWithFire =
                {
                    maxPartySize = 4,
                    getHeldQuest = function() return nil end,
                    setup =
                    {
                        questIds = { 110100, 110101, 110102 },
                        companies = { [110100] = { company = 1, before = {}, rankField = 'maelstromRank' } },
                        crystalFlags = {},
                        enlistedRank = 11,
                        recruitRank = 10,
                    },
                },
            })
        env.Quest = { getByQuestId = function() return nil end }
        return command
    end

    before_each(function()
        messages = {}
        player = newPlayer(messages)
        player.getPartyEntrants = function() return {} end
        -- Setting the caller up before the lookup would call these.
        for _, name in ipairs({ 'setGrandCompany', 'completeQuest', 'addQuest' }) do
            player[name] = function() error('the caller was changed: ' .. name) end
        end
    end)

    it('refuses !raidprep ifrit_normal', function()
        loadUnregistered('raidprep').onTrigger(player, 'ifrit_normal')
        assert(messages[1] ~= nil and messages[1].channel == bahamut.messageType.SYSTEM_ERROR and
            messages[1].text == refusal, tostring(messages[1] and messages[1].text))
    end)

    it('refuses !raid ifrit_normal', function()
        loadUnregistered('raid').onTrigger(player, 'ifrit_normal')
        assert(messages[1] ~= nil and messages[1].channel == bahamut.messageType.SYSTEM_ERROR and
            messages[1].text == refusal, tostring(messages[1] and messages[1].text))
    end)
end)

describe('guildleve GM command', function()
    local messages, command, caller, env, calls, gmLevel

    local usage = 'Usage: !guildleve list [regional|local] | status | accept <id> | start <id> [difficulty] | reset <id>'

    -- A running director owned by the caller; fields override the started defaults.
    local function newDirector(fields)
        local director = { guildleveId = 7, startTime = 100, isCompleted = false, isFailed = false, isPartyParticipant = false, partyParticipantCount = 0 }
        for key, value in pairs(fields or {}) do
            director[key] = value
        end

        director.abandonGuildleve = function() calls[#calls + 1] = 'abandon' end
        director.endDirector = function() calls[#calls + 1] = 'endDirector' end
        return director
    end

    local function newCaller(director)
        local player = newPlayer(messages,
            {
                guildleveDirector = director,
                zone = { contentFinished = function() calls[#calls + 1] = 'contentFinished' end },
            })
        player.getGmLevel = function() return gmLevel end
        return player
    end

    before_each(function()
        messages = {}
        calls = {}
        gmLevel = 5
        local definitions = {}
        for guildleveId = 1, 40 do
            definitions[guildleveId + 1000] = { category = 'local' }
        end

        definitions[30] = { category = 'regional' }
        definitions[7] = { category = 'regional', contentScript = 'content/Battlecraft' }
        local worldManager =
        {
            gmAcceptGuildleve = function(_self, id) calls[#calls + 1] = 'accept ' .. id end,
            gmRestoreGuildleveAllowance = function(_self, id) calls[#calls + 1] = 'restore ' .. id end,
        }
        command, env = loadCommand('guildleve',
            {
                guildleve =
                {
                    _byId = definitions,
                    getById = function(id) return definitions[id] end,
                    startAccepted = function(_player, id, difficulty) calls[#calls + 1] = 'start ' .. id .. ' ' .. difficulty end,
                },
            }, worldManager)
        env.getGuildleveData = function(id) return id == 7 and { plateId = 1, markerZoneId = 0 } or nil end
        caller = newCaller(nil)
    end)

    it('lists a category sorted by id', function()
        command.onTrigger(caller, 'list regional')
        assert(#messages == 2 and messages[1].channel == bahamut.messageType.SYSTEM and
            messages[1].sender == '[guildleve] ')
        assert(messages[1].text == '2 regional guildleves:' and messages[2].text == '7, 30', messages[2].text)
    end)

    it('lists both categories and splits a long one into lines', function()
        command.onTrigger(caller, 'LIST')
        assert(#messages == 2 + 1 + 3, #messages)
        assert(messages[3].text == '40 local guildleves:')
        assert(messages[4].text == '1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008, 1009, 1010, 1011, 1012, 1013, 1014, 1015, 1016',
            messages[4].text)
        assert(messages[6].text == '1033, 1034, 1035, 1036, 1037, 1038, 1039, 1040', messages[6].text)
    end)

    it('says when a category has no loaded definition', function()
        command = loadCommand('guildleve', { guildleve = { _byId = {} } })
        command.onTrigger(caller, 'list local')
        assert(#messages == 1 and messages[1].text == 'No local guildleves are loaded.')
    end)

    it('reports the active regional guildleve', function()
        caller.getGuildleveDirector = function()
            return { guildleveId = 7, isCompleted = false, isFailed = false, selectedDifficulty = 2, attemptCount = 3, aimsComplete = false }
        end
        command.onTrigger(caller, 'status')
        caller.getGuildleveDirector = function()
            return { guildleveId = 7, isCompleted = true, isFailed = false, selectedDifficulty = 0, attemptCount = 1, aimsComplete = true }
        end
        command.onTrigger(caller, 'status')
        assert(messages[1].text == 'Guildleve 7: in progress, difficulty index 2, attempt 3, aims not complete.', messages[1].text)
        assert(messages[2].text == 'Guildleve 7: completed, difficulty index 0, attempt 1, aims complete.', messages[2].text)
    end)

    it('says when no regional guildleve is active', function()
        command.onTrigger(caller, 'status')
        assert(#messages == 1 and messages[1].text == 'No regional guildleve is active.')
    end)

    it('refuses a missing verb, an unshipped verb and a bad category', function()
        command.onTrigger(caller, nil)
        command.onTrigger(caller, 'cancel 7')
        command.onTrigger(caller, 'list fishing')
        command.onTrigger(caller, 'status now')
        assert(#messages == 8 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1].text == 'A guildleve verb is required.')
        assert(messages[3].text == 'Unknown guildleve verb "cancel".')
        assert(messages[5].text == 'The list category must be regional or local (got "fishing").', messages[5].text)
        assert(messages[7].text == '"status" takes no argument.')
        assert(messages[8].text == usage, messages[8].text)
    end)

    it('refuses a missing or bad id and a bad difficulty before anything changes', function()
        command.onTrigger(caller, 'accept')
        command.onTrigger(caller, 'reset 0')
        command.onTrigger(caller, 'start 7.5')
        command.onTrigger(caller, 'reset 7 2')
        command.onTrigger(caller, 'start 7 6')
        assert(#messages == 10 and #calls == 0)
        assert(messages[1].text == '"accept" needs a positive Guildleve id.', messages[1].text)
        assert(messages[2].text == usage)
        assert(messages[3].text == '"reset" needs a positive Guildleve id (got "0").', messages[3].text)
        assert(messages[5].text == '"start" needs a positive Guildleve id (got "7.5").', messages[5].text)
        assert(messages[7].text == '"reset" takes only an id.', messages[7].text)
        assert(messages[9].text == 'The difficulty must be 1 to 5 (got "6").', messages[9].text)
    end)

    it('refuses each verb below its GM level without changing anything', function()
        for _, tier in ipairs({ { 'accept', 3 }, { 'start', 3 }, { 'reset', 4 } }) do
            gmLevel = tier[2] - 1
            command.onTrigger(caller, tier[1] .. ' 7')
        end

        assert(#messages == 3 and #calls == 0)
        assert(messages[1].channel == bahamut.messageType.SYSTEM_ERROR and messages[1].sender == '[guildleve] ')
        assert(messages[1].text == 'accept needs GM level 3.', messages[1].text)
        assert(messages[2].text == 'start needs GM level 3.', messages[2].text)
        assert(messages[3].text == 'reset needs GM level 4.', messages[3].text)
    end)

    it('refuses an unknown or local id for every verb', function()
        for _, verb in ipairs({ 'accept', 'start', 'reset' }) do
            command.onTrigger(caller, verb .. ' 99')
            command.onTrigger(caller, verb .. ' 1001')
        end

        assert(#messages == 6 and #calls == 0)
        assert(messages[1].text == '99 is not a loaded regional Guildleve.', messages[1].text)
        assert(messages[6].text == '1001 is not a loaded regional Guildleve.', messages[6].text)
    end)

    it('asks the world manager to accept a regional id', function()
        command.onTrigger(caller, '  ACCEPT  7 ')
        assert(#messages == 0 and #calls == 1 and calls[1] == 'accept 7', calls[1])
    end)

    it('refuses to start a held back guildleve', function()
        env.getGuildleveData = function(id) return { plateId = 1, markerZoneId = 0, heldBack = id == 7 } end
        command.onTrigger(caller, 'start 7')
        assert(#calls == 0, table.concat(calls, ','))
        assert(messages[1].text == 'Guildleve 7 is held back and cannot be started.', messages[1].text)
        env.getGuildleveData = function() return { plateId = 1, markerZoneId = 0, heldBack = false } end
        command.onTrigger(caller, 'start 7')
        assert(table.concat(calls, ',') == 'start 7 1', table.concat(calls, ','))
    end)

    it('starts an accepted id at difficulty 1 by default or at the one given', function()
        command.onTrigger(caller, 'start 7')
        command.onTrigger(caller, 'start 7 5')
        assert(table.concat(calls, ',') == 'start 7 1,start 7 5', table.concat(calls, ','))
        assert(#messages == 2 and messages[1].channel == bahamut.messageType.SYSTEM)
        assert(messages[1].text == 'Requested Guildleve 7 start at difficulty 1.', messages[1].text)
        assert(messages[2].text == 'Requested Guildleve 7 start at difficulty 5.', messages[2].text)
    end)

    it('refuses a start outside the zone of the first marker', function()
        env.getGuildleveData = function(id) return id == 7 and { plateId = 1, markerZoneId = 133 } or nil end
        command.onTrigger(caller, 'start 7')
        assert(#calls == 0, table.concat(calls, ','))
        assert(#messages == 1 and
            messages[1].text == 'Guildleve 7 starts in zone 133; you are in zone 166.', messages[1].text)
    end)

    it('refuses a start from a private area', function()
        caller.getPrivateArea = function() return { name = 'QuestSpawned', type = 0 } end
        command.onTrigger(caller, 'start 7')
        assert(#calls == 0, table.concat(calls, ','))
        assert(#messages == 1 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR and
            messages[1].text == 'Leave the private area before starting a Guildleve.', messages[1].text)
    end)

    it('does not start an id without content or while another runs', function()
        command.onTrigger(caller, 'start 30')
        caller = newCaller(newDirector())
        command.onTrigger(caller, 'start 7')
        assert(#calls == 0 and #messages == 2)
        assert(messages[1].text == 'Guildleve 30 is not yet available.', messages[1].text)
        assert(messages[2].text == 'A Guildleve is already running here.', messages[2].text)
    end)

    it('abandons a running attempt, finishes its area and then restores the allowance', function()
        caller = newCaller(newDirector())
        command.onTrigger(caller, 'reset 7')
        assert(#messages == 0)
        assert(table.concat(calls, ',') == 'abandon,contentFinished,endDirector,restore 7', table.concat(calls, ','))
    end)

    it('refuses a reset with no running attempt and suggests starting an accepted one', function()
        command.onTrigger(caller, 'reset 7')
        assert(#calls == 0 and #messages == 2)
        assert(messages[1].channel == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1].text == 'Guildleve 7 has no running attempt here; nothing changed.', messages[1].text)
        assert(messages[2].channel == bahamut.messageType.SYSTEM and messages[2].text:find('start it first', 1, true), messages[2].text)
    end)

    it('does not start an id while the caller is in other content', function()
        caller.getContentGroupId = function() return 5 end
        command.onTrigger(caller, 'start 7')
        assert(#calls == 0 and #messages == 1)
        assert(messages[1].text == 'Leave the current content before starting a Guildleve.', messages[1].text)
    end)

    it('refuses a reset while the run has party participants', function()
        caller = newCaller(newDirector({ partyParticipantCount = 2 }))
        command.onTrigger(caller, 'reset 7')
        assert(#calls == 0 and #messages == 1)
        assert(messages[1].text == 'Guildleve 7 has party participants (2); nothing changed.', messages[1].text)
    end)

    it('refuses a reset for another id, a party mirror, an unstarted or a finished run', function()
        for _, fields in ipairs({ { guildleveId = 30 }, { isPartyParticipant = true }, { startTime = 0 }, { isCompleted = true }, { isFailed = true } }) do
            caller = newCaller(newDirector(fields))
            command.onTrigger(caller, 'reset 7')
        end

        assert(#calls == 0 and #messages == 5)
        assert(messages[1].text == 'Guildleve 7 has no running attempt here; nothing changed.', messages[1].text)
    end)
end)

describe('behest GM command', function()
    local messages, gmBehestCalls, gmLevel, command, caller

    -- Each verb with the GM level it needs.
    local tiers = { { 'status', 1 }, { 'signup', 3 }, { 'start', 3 }, { 'reset', 4 } }

    before_each(function()
        messages = {}
        gmBehestCalls = {}
        gmLevel = 5
        local worldManager = { gmBehest = function(_self, op) gmBehestCalls[#gmBehestCalls + 1] = op end }
        command = loadCommand('behest', nil, worldManager)
        caller = newPlayer(messages)
        caller.getGmLevel = function() return gmLevel end
    end)

    it('refuses a missing verb, an unshipped verb and an argument', function()
        command.onTrigger(caller, nil)
        command.onTrigger(caller, 'cancel')
        command.onTrigger(caller, 'reset now')
        assert(#messages == 6 and messages[1].channel == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1].text == 'A behest verb is required.')
        assert(messages[3].text == 'Unknown behest verb "cancel".')
        assert(messages[5].text == '"reset" takes no argument.')
        assert(messages[6].text == 'Usage: !behest status | signup | start | reset', messages[6].text)
        assert(#gmBehestCalls == 0)
    end)

    it('refuses each verb below its GM level without asking the world manager', function()
        for _, tier in ipairs(tiers) do
            gmLevel = tier[2] - 1
            command.onTrigger(caller, tier[1])
        end

        assert(#messages == 4 and #gmBehestCalls == 0)
        assert(messages[1].channel == bahamut.messageType.SYSTEM_ERROR and messages[1].sender == '[behest] ')
        assert(messages[1].text == 'status needs GM level 1.', messages[1].text)
        assert(messages[2].text == 'signup needs GM level 3.', messages[2].text)
        assert(messages[3].text == 'start needs GM level 3.', messages[3].text)
        assert(messages[4].text == 'reset needs GM level 4.', messages[4].text)
    end)

    it('passes each verb to the world manager at its GM level', function()
        for _, tier in ipairs(tiers) do
            gmLevel = tier[2]
            command.onTrigger(caller, '  ' .. string.upper(tier[1]) .. '  ')
        end

        assert(#messages == 0)
        assert(table.concat(gmBehestCalls, ',') == 'status,signup,start,reset', table.concat(gmBehestCalls, ','))
    end)
end)
