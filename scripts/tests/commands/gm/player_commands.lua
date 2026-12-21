-----------------------------------
-- Spec: GM Player Commands
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/music.lua')
dofile('scripts/enum/mount_state.lua')

local function newSandboxEnv(worldManager)
    local env = { getWorldManager = function() return worldManager end }
    for _, name in ipairs(
        {
            'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'string',
            'table', 'math', 'assert', 'setmetatable', 'getmetatable', 'unpack',
        }) do
        env[name] = _G[name]
    end

    -- Real message-channel vocabulary; converted commands read it at run time.
    env.bahamut                          = { messageType = bahamut.messageType, gameMessage = bahamut.gameMessage, musicMode = bahamut.musicMode, musicSong = bahamut.musicSong, mountState = bahamut.mountState, nameKey = bahamut.nameKey }
    env._G                               = env
    local gmCommandsChunk, gmCommandsErr = loadfile('scripts/globals/gm_commands.lua')
    assert(gmCommandsChunk, 'failed to load gm commands: ' .. tostring(gmCommandsErr))
    setfenv(gmCommandsChunk, env)
    gmCommandsChunk()
    return env
end

local function loadClassNames(env)
    local chunk, err = loadfile('scripts/enum/class_name.lua')
    assert(chunk, 'failed to load class_name enum: ' .. tostring(err))
    setfenv(chunk, env)
    chunk()
    return env
end

-- The class/job catalog lands in the sandbox's own bahamut table, so seeding it
-- for every command is inert for the ones that never read it.
local function loadCommand(name, worldManager)
    local env = loadClassNames(newSandboxEnv(worldManager or {}))

    local utilsChunk, utilsErr = loadfile('scripts/utils/utils.lua')
    assert(utilsChunk, 'failed to load utils: ' .. tostring(utilsErr))
    setfenv(utilsChunk, env)
    utilsChunk()

    local chunk, err = loadfile('scripts/commands/gm/' .. name .. '.lua')
    assert(chunk, 'failed to load ' .. name .. ': ' .. tostring(err))
    setfenv(chunk, env)
    return chunk(), env
end

local function record(calls, name)
    return function(_self, ...)
        calls[#calls + 1] = { name = name, args = { ... } }
    end
end

local function findCall(calls, name)
    for i = 1, #calls do
        if calls[i].name == name then
            return calls[i]
        end
    end

    return nil
end

local function findByOpcode(clientSends, opcode)
    for i = 1, #clientSends do
        if clientSends[i].opcode == opcode then
            return clientSends[i]
        end
    end

    return nil
end

local function opcodeIndex(clientSends, opcode)
    for i = 1, #clientSends do
        if clientSends[i].opcode == opcode then
            return i
        end
    end

    return nil
end

describe('GM player-state command modules', function()
    local function makePlayer()
        local calls = {}
        local player =
        {
            actorId = 0x100,
            actorName = 'Aldric',
            className = 'Player',
            getID = function(self) return self.actorId end,
            getName = function(self) return self.actorName end,
            getCursorTarget = function() return nil end,
            isAlive = function() return true end,
            isDead = function() return false end,
            sendMessage = function(_self, ...) calls[#calls + 1] = { name = 'sendMessage', args = { ... } } end,
            setHP = function(_self, ...) calls[#calls + 1] = { name = 'setHP', args = { ... } } end,
            setMP = function(_self, ...) calls[#calls + 1] = { name = 'setMP', args = { ... } } end,
            setTP = function(_self, ...) calls[#calls + 1] = { name = 'setTP', args = { ... } } end,
            addStatusEffect = function(_self, ...) calls[#calls + 1] = { name = 'addStatusEffect', args = { ... } } end,
            removeStatusEffect = function(_self, ...) calls[#calls + 1] = { name = 'removeStatusEffect', args = { ... } } end,
            setMod = function(_self, ...) calls[#calls + 1] = { name = 'setMod', args = { ... } } end,
            graphicChange = function(_self, ...) calls[#calls + 1] = { name = 'graphicChange', args = { ... } } end,
            sendAppearance = function(_self, ...) calls[#calls + 1] = { name = 'sendAppearance', args = { ... } } end,
            raise = function(_self, ...) calls[#calls + 1] = { name = 'raise', args = { ... } } end,
        }
        return player, calls
    end

    it('hp, mp, and tp use their matching player setter', function()
        for _, entry in ipairs({ { 'hp', 'setHP' }, { 'mp', 'setMP' }, { 'tp', 'setTP' } }) do
            local command, env = loadCommand(entry[1])
            local player, calls = makePlayer()
            env.getWorldManager = function() return { getPCInWorld = function() return nil end } end

            command.onTrigger(player, '250')

            local call = findCall(calls, entry[2])
            assert(call ~= nil and call.args[1] == 250, entry[1] .. ' should pass the requested amount')
            local report = findCall(calls, 'sendMessage')
            assert(report ~= nil and report.args[1] == 32 and report.args[3] ==
                string.format("Requested Aldric's %s set to 250.", string.upper(entry[1])),
                entry[1] .. ' should report the self target as requested')
        end
    end)

    it('hp, mp, and tp prefer a selected player and otherwise use the caller', function()
        for _, entry in ipairs({ { 'hp', 'setHP' }, { 'mp', 'setMP' }, { 'tp', 'setTP' } }) do
            local command, env = loadCommand(entry[1])
            local player, callerCalls = makePlayer()
            local target, targetCalls = makePlayer()
            target.actorId = 0x200
            target.actorName = 'Selected Player'
            player.getCursorTarget = function() return target end
            env.getWorldManager = function() return { getPCInWorld = function() return nil end } end

            command.onTrigger(player, '250')
            assert(findCall(targetCalls, entry[2]) ~= nil,
                entry[1] .. ' should prefer the selected player')
            assert(findCall(callerCalls, entry[2]) == nil,
                entry[1] .. ' should not mutate the caller while a player is selected')

            local mob, mobCalls = makePlayer()
            mob.className = 'Monster'
            player.getCursorTarget = function() return mob end
            command.onTrigger(player, '300')
            if entry[1] == 'hp' then
                -- hp also sets a selected mob's health.
                assert(findCall(mobCalls, entry[2]) ~= nil, 'hp should set a selected mob')
                assert(findCall(callerCalls, entry[2]) == nil, 'hp should not mutate the caller while a mob is selected')
            else
                assert(findCall(callerCalls, entry[2]) ~= nil,
                    entry[1] .. ' should fall back to the caller for a non-player target')
            end
        end
    end)

    it('preserves two-word names for every optional player target', function()
        local cases =
        {
            { 'hp',        '500 Limsatwo Test',            'setHP' },
            { 'mp',        '500 Limsatwo Test',            'setMP' },
            { 'tp',        '500 Limsatwo Test',            'setTP' },
            { 'addeffect', 'Limsatwo Test 223165 0 0 0 0', 'addStatusEffect' },
            { 'deleffect', 'Limsatwo Test 223165',         'removeStatusEffect' },
            { 'setmod',    '114 1 Limsatwo Test',          'setMod' },
            { 'setmodel',  '1234 5 Limsatwo Test',         'graphicChange' },
            { 'raise',     'Limsatwo Test',                'raise' },
        }
        for _, entry in ipairs(cases) do
            local command, env = loadCommand(entry[1])
            local player = makePlayer()
            local target, calls = makePlayer()
            target.actorId = 0x200
            target.actorName = 'Limsatwo Test'
            target.isDead = function() return true end
            env.getWorldManager = function()
                return
                {
                    getPCInWorld = function(_self, name)
                        assert(name == 'Limsatwo Test',
                            entry[1] .. ' should preserve the complete target name')
                        return target
                    end,
                }
            end

            command.onTrigger(player, entry[2])

            assert(findCall(calls, entry[3]) ~= nil,
                entry[1] .. ' should mutate the resolved two-word player')
        end
    end)

    it('translates effect arguments into the Bahamut status binding order', function()
        local command, env = loadCommand('addeffect')
        local player, calls = makePlayer()
        env.getWorldManager = function() return { getPCInWorld = function() return nil end } end

        command.onTrigger(player, '223165 100 240 2 3')

        local call = findCall(calls, 'addStatusEffect')
        assert(call ~= nil, 'addeffect should invoke addStatusEffect')
        assert(call.args[1] == 223165 and call.args[2] == 2 and call.args[3] == 100
            and call.args[4] == 240 and call.args[5] == 3,
            'addeffect should pass id, tier, magnitude, duration, and tick')
    end)

    it('uses Bahamut status storage defaults and bounds', function()
        local command, env = loadCommand('addeffect')
        local player, calls = makePlayer()
        env.getWorldManager = function() return { getPCInWorld = function() return nil end } end

        command.onTrigger(player, '223165')
        local call = findCall(calls, 'addStatusEffect')
        assert(call ~= nil and call.args[1] == 223165 and call.args[2] == 0
            and call.args[3] == 0 and call.args[4] == 0 and call.args[5] == 0,
            'addeffect should default every Bahamut status field to zero')

        local rejectedPlayer, rejectedCalls = makePlayer()
        command.onTrigger(rejectedPlayer, '199999')
        command.onTrigger(rejectedPlayer, '265536')
        command.onTrigger(rejectedPlayer, '223165 0 0 256 0')
        assert(findCall(rejectedCalls, 'addStatusEffect') == nil,
            'addeffect should reject ids and tiers outside Bahamut storage')
    end)

    it('deleffect, setmod, setmodel, and raise call their existing player surfaces', function()
        local player, calls = makePlayer()
        local deleffect, deleffectEnv = loadCommand('deleffect')
        deleffectEnv.getWorldManager = function() return { getPCInWorld = function() return nil end } end
        deleffect.onTrigger(player, '223165')

        local setmod = loadCommand('setmod')
        player.getCursorTarget = function() return player end
        setmod.onTrigger(player, '114 1')

        local setmodel, setmodelEnv = loadCommand('setmodel')
        setmodelEnv.getWorldManager = function() return { getPCInWorld = function() return nil end } end
        setmodel.onTrigger(player, '1234 5')

        local raise, raiseEnv = loadCommand('raise')
        raiseEnv.getWorldManager = function() return { getPCInWorld = function() return nil end } end
        player.isDead = function() return true end
        raise.onTrigger(player)

        assert(findCall(calls, 'removeStatusEffect') ~= nil, 'deleffect should remove the effect')
        assert(findCall(calls, 'setMod') ~= nil, 'setmod should set the modifier')
        assert(findCall(calls, 'graphicChange') ~= nil and findCall(calls, 'sendAppearance') ~= nil,
            'setmodel should mutate and publish appearance')
        local raiseCall = findCall(calls, 'raise')
        assert(raiseCall ~= nil and #raiseCall.args == 0, 'raise should not forward an ignored power')
        local raiseReport
        for _, call in ipairs(calls) do
            if call.name == 'sendMessage' then
                raiseReport = call
            end
        end

        assert(raiseReport ~= nil and raiseReport.args[1] == 32 and raiseReport.args[3] == 'Requested a raise for Aldric.',
            'raise should report the self target as requested')
    end)

    it('treats the raise argument only as a connected player name', function()
        local command, env = loadCommand('raise')
        local player, calls = makePlayer()
        local target =
        {
            getID = function() return 0x200 end,
            getName = function() return 'Limsatwo Test' end,
            isDead = function() return true end,
            raise = function(_self, ...)
                calls[#calls + 1] = { name = 'namedRaise', args = { ... } }
            end,
        }
        env.getWorldManager = function()
            return
            {
                getPCInWorld = function(_self, name)
                    return name == 'Limsatwo Test' and target or nil
                end,
            }
        end

        command.onTrigger(player, 'Limsatwo Test')

        local call = findCall(calls, 'namedRaise')
        assert(call ~= nil and #call.args == 0,
            'named raise should call the target without an imported power parameter')
    end)

    it('bounds numeric models to the uint32 appearance slot contract', function()
        local command, env = loadCommand('setmodel')
        env.getWorldManager = function() return { getPCInWorld = function() return nil end } end
        local player, calls = makePlayer()

        command.onTrigger(player, '4294967295 27')
        local accepted = findCall(calls, 'graphicChange')
        assert(accepted ~= nil and accepted.args[1] == 27
            and accepted.args[2] == 4294967295,
            'setmodel should accept the full uint32 appearance value')

        local rejectedPlayer, rejectedCalls = makePlayer()
        local baseTonumber = env.tonumber
        env.tonumber = function(value)
            if value == 'nan' then
                return 0 / 0
            end

            return baseTonumber(value)
        end
        command.onTrigger(rejectedPlayer, '4294967296 1')
        command.onTrigger(rejectedPlayer, '1e309 1')
        command.onTrigger(rejectedPlayer, 'nan 1')
        assert(findCall(rejectedCalls, 'graphicChange') == nil,
            'setmodel should reject overflow and non-finite appearance values')
    end)

    it('dispatches resource, effect, modifier, and appearance actions through the real Lua host', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = 0x100, gmLevel = 3, mp = 1000, mpMax = 1000 })
        local named = app:newPlayer(
            {
                sessionId = 0x200,
                name = 'Limsatwo Test',
                hp = 1000,
                hpMax = 1000,
            })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'player-state dispatch login should succeed (error=' .. loginResult.errorName .. ')')
        assert(named:login().succeeded, 'named player-state target login should succeed')

        local hpResult = player:sendChat('!hp 40')
        assert(hpResult.succeeded, 'hp dispatch should succeed')
        assert(player.hp == 40, 'hp dispatch should mutate runtime HP')
        assert(findByOpcode(hpResult.clientSends, 0x0137) ~= nil,
            'hp dispatch should publish the changed resource state')
        local mpResult = player:sendChat('!mp 35')
        assert(mpResult.succeeded, 'mp dispatch should succeed')
        assert(player.mp == 35, 'mp dispatch should mutate runtime MP')
        assert(findByOpcode(mpResult.clientSends, 0x0137) ~= nil,
            'mp dispatch should publish the changed resource state')
        local tpResult = player:sendChat('!tp 1250')
        assert(tpResult.succeeded, 'tp dispatch should succeed')
        assert(player.tp == 1250, 'tp dispatch should mutate runtime TP')
        assert(findByOpcode(tpResult.clientSends, 0x0137) ~= nil,
            'tp dispatch should publish the changed resource state')
        assert(player:sendChat('!hp 45 Limsatwo Test').succeeded,
            'hp dispatch should accept a two-word player name')
        assert(named.hp == 45, 'hp dispatch should mutate the complete named target')
        local namedDrain = named:drainPendingSessionSends()
        assert(namedDrain.succeeded,
            'named hp target drain should succeed (error=' .. namedDrain.errorName .. ')')
        assert(findByOpcode(namedDrain.clientSends, 0x0137) ~= nil,
            'named hp dispatch should route the changed resource state to the target')
        assert(player:sendChat('!addeffect 223165 100 240 0 0').succeeded,
            'addeffect dispatch should succeed')
        assert(player:sendChat('!deleffect 223165').succeeded,
            'deleffect dispatch should succeed')
        assert(player:sendChat('!setmod 114 1 Aldric').succeeded,
            'setmod dispatch should succeed')

        local appearanceResult = player:sendChat('!setmodel 1234 5')
        assert(appearanceResult.succeeded, 'setmodel dispatch should succeed')
        local sawAppearance = false
        for i = 1, #appearanceResult.clientSends do
            if appearanceResult.clientSends[i].opcode == 0x00D6 then
                sawAppearance = true
            end
        end

        assert(sawAppearance, 'setmodel dispatch should emit SetActorAppearance')
    end)
end)

describe('GM player tools', function()
    -- { abbreviation, classId, jobId (0 for a class), display name }
    local expectedClassJobs =
    {
        { 'PUG', 2,  0,  'Pugilist' },
        { 'GLA', 3,  0,  'Gladiator' },
        { 'MRD', 4,  0,  'Marauder' },
        { 'ARC', 7,  0,  'Archer' },
        { 'LNC', 8,  0,  'Lancer' },
        { 'THM', 22, 0,  'Thaumaturge' },
        { 'CNJ', 23, 0,  'Conjurer' },
        { 'CRP', 29, 0,  'Carpenter' },
        { 'BSM', 30, 0,  'Blacksmith' },
        { 'ARM', 31, 0,  'Armorer' },
        { 'GSM', 32, 0,  'Goldsmith' },
        { 'LTW', 33, 0,  'Leatherworker' },
        { 'WVR', 34, 0,  'Weaver' },
        { 'ALC', 35, 0,  'Alchemist' },
        { 'CUL', 36, 0,  'Culinarian' },
        { 'MIN', 39, 0,  'Miner' },
        { 'BTN', 40, 0,  'Botanist' },
        { 'FSH', 41, 0,  'Fisher' },
        { 'MNK', 2,  15, 'Monk' },
        { 'PLD', 3,  16, 'Paladin' },
        { 'WAR', 4,  17, 'Warrior' },
        { 'BRD', 7,  18, 'Bard' },
        { 'DRG', 8,  19, 'Dragoon' },
        { 'BLM', 22, 26, 'Black Mage' },
        { 'WHM', 23, 27, 'White Mage' },
    }

    local function countKeys(value)
        local count = 0
        for _ in pairs(value) do
            count = count + 1
        end

        return count
    end

    it('preserves the complete class and job identity catalog', function()
        local env = loadClassNames(newSandboxEnv({}))
        local classNames = env.bahamut.className
        local jobNames = env.bahamut.jobName

        local expectedClasses = 0
        local expectedJobs = 0
        for _, expected in ipairs(expectedClassJobs) do
            local abbreviation, classId, jobId, displayName = unpack(expected)
            if jobId == 0 then
                expectedClasses = expectedClasses + 1
                local row = classNames[classId]
                assert(row ~= nil, displayName .. ' class row missing')
                assert(row[1] == abbreviation and row[2] == displayName,
                    displayName .. ' class row mismatch')
            else
                expectedJobs = expectedJobs + 1
                local row = jobNames[jobId]
                assert(row ~= nil, displayName .. ' job row missing')
                assert(row[1] == abbreviation and row[2] == displayName,
                    displayName .. ' job row mismatch')
                assert(row[3] == classId, displayName .. ' base class id mismatch')
                assert(classNames[row[3]] ~= nil,
                    displayName .. ' base class id must name a class row')
            end
        end

        assert(countKeys(classNames) == expectedClasses,
            'class name row count mismatch')
        assert(countKeys(jobNames) == expectedJobs,
            'job name row count mismatch')
    end)

    it('resolves every class and job by name and id', function()
        local command = loadCommand('setjob')
        local selectedClassId
        local selectedJobId
        local player =
        {
            setClassJob = function(_self, classId, jobId)
                selectedClassId = classId
                selectedJobId = jobId
            end,
            sendMessage = function() end,
        }

        for _, expected in ipairs(expectedClassJobs) do
            local abbreviation, classId, jobId, displayName = unpack(expected)
            command.onTrigger(player, displayName)
            assert(selectedClassId == classId and selectedJobId == jobId,
                displayName .. ' name dispatch mismatch')

            selectedClassId = nil
            selectedJobId = nil
            command.onTrigger(player, tostring(jobId ~= 0 and jobId or classId))
            assert(selectedClassId == classId and selectedJobId == jobId,
                displayName .. ' id dispatch mismatch')

            selectedClassId = nil
            selectedJobId = nil
            command.onTrigger(player, string.lower(abbreviation))
            assert(selectedClassId == classId and selectedJobId == jobId,
                displayName .. ' abbreviation dispatch mismatch')
        end
    end)

    it('points a job setjob at addactions for job actions', function()
        local command = loadCommand('setjob')
        local sent = {}
        local player =
        {
            setClassJob = function() end,
            sendMessage = function(_self, _type, _sender, text) sent[#sent + 1] = text end,
        }
        command.onTrigger(player, 'Paladin')
        assert(string.find(sent[1], '!addactions paladin', 1, true), sent[1])
        sent = {}
        command.onTrigger(player, 'Gladiator')
        assert(not string.find(sent[1], 'addactions', 1, true), sent[1])
    end)

    it('resolves class and job names with underscore and spacing variants', function()
        local command = loadCommand('setjob')
        local selected
        local player =
        {
            setClassJob = function(_self, classId, jobId) selected = { classId, jobId } end,
            sendMessage = function() end,
        }

        for _, spelling in ipairs({ 'black_mage', ' Black  Mage ', 'BLACK_MAGE' }) do
            selected = nil
            command.onTrigger(player, spelling)
            assert(selected ~= nil and selected[1] == 22 and selected[2] == 26, spelling)
        end

        selected = nil
        command.onTrigger(player, 'BlackMage')
        assert(selected == nil, 'a name without its word separator does not match')
    end)

    it('routes named 1.x jobs, maximum resources, and mounts', function()
        local calls = {}
        local mountState = 0
        local target =
        {
            getName = function() return 'Target Player' end,
            setMaxHP = record(calls, 'targetSetMaxHP'),
            setMaxMP = record(calls, 'targetSetMaxMP'),
        }
        local worldManager =
        {
            getPCInWorld = function(_self, name)
                return name == 'Target Player' and target or nil
            end,
        }
        local player =
        {
            getName = function() return 'Caller' end,
            setClassJob = record(calls, 'setClassJob'),
            setMaxHP = record(calls, 'setMaxHP'),
            setMaxMP = record(calls, 'setMaxMP'),
            getMountState = function() return mountState end,
            resetMusic = record(calls, 'resetMusic'),
            changeMusic = record(calls, 'changeMusic'),
            setMountState = function(_self, value)
                calls[#calls + 1] = { name = 'setMountState', args = { value } }
                mountState = value
            end,
            changeSpeed = record(calls, 'changeSpeed'),
            changeState = record(calls, 'changeState'),
            sendMessage = record(calls, 'sendMessage'),
        }

        loadCommand('setjob', worldManager).onTrigger(player, 'Black Mage')
        loadCommand('setmaxhp', worldManager).onTrigger(player, '3210 Target Player')
        loadCommand('setmaxmp', worldManager).onTrigger(player, '654')
        loadCommand('mount', worldManager).onTrigger(player, 'goobbue')
        loadCommand('mount', worldManager).onTrigger(player, 'dismount')

        local job = findCall(calls, 'setClassJob')
        assert(job ~= nil and job.args[1] == 22 and job.args[2] == 26,
            'setjob should map Black Mage to Thaumaturge class 22 and job 26')
        assert(findCall(calls, 'targetSetMaxHP').args[1] == 3210,
            'setmaxhp should resolve the full target name')
        assert(findCall(calls, 'setMaxMP').args[1] == 654,
            'setmaxmp should default to the caller')
        local requested = {}
        for _, call in ipairs(calls) do
            if call.name == 'sendMessage' and call.args[1] == 32
                and string.find(call.args[3], 'max', 1, true) then
                requested[#requested + 1] = call.args[3]
            end
        end

        assert(requested[1] == "Requested Target Player's max HP set to 3210.", tostring(requested[1]))
        assert(requested[2] == "Requested Caller's max MP set to 654.", tostring(requested[2]))
        local mountReports = {}
        for _, call in ipairs(calls) do
            if call.name == 'sendMessage' and call.args[1] == 32
                and string.find(call.args[3], 'mount', 1, true) then
                mountReports[#mountReports + 1] = call.args[3]
            end
        end

        assert(mountReports[1] == 'Requested goobbue mount.', tostring(mountReports[1]))
        assert(mountReports[2] == 'Requested dismount.', tostring(mountReports[2]))
        local mountState = findCall(calls, 'setMountState')
        assert(mountState ~= nil and mountState.args[1] == 2,
            'mount goobbue should use mount state 2')
        local music = findCall(calls, 'changeMusic')
        assert(music ~= nil and music.args[1] == 4 and music.args[2] == 98,
            'mount goobbue should keep song 98 and fade mode 4')
        assert(findCall(calls, 'resetMusic') ~= nil,
            'dismount should restore zone music')
        assert(findCall(calls, 'changeSpeed') == nil,
            'mount commands should leave configured speed to the native owner')
    end)

    it('rejects unknown jobs, invalid resources, missing players, and mount modes', function()
        local calls = {}
        local worldManager = { getPCInWorld = function() return nil end }
        local player =
        {
            setClassJob = record(calls, 'setClassJob'),
            setMaxHP = record(calls, 'setMaxHP'),
            setMaxMP = record(calls, 'setMaxMP'),
            getMountState = function() return 0 end,
            resetMusic = record(calls, 'resetMusic'),
            changeMusic = record(calls, 'changeMusic'),
            setMountState = record(calls, 'setMountState'),
            changeSpeed = record(calls, 'changeSpeed'),
            changeState = record(calls, 'changeState'),
            sendMessage = record(calls, 'sendMessage'),
        }

        loadCommand('setjob', worldManager).onTrigger(player, 'blue mage')
        loadCommand('setmaxhp', worldManager).onTrigger(player, '0')
        loadCommand('setmaxhp', worldManager).onTrigger(player, '100 Missing Player')
        loadCommand('setmaxmp', worldManager).onTrigger(player, '65536')
        loadCommand('mount', worldManager).onTrigger(player, 'magitek')
        loadCommand('mount', worldManager).onTrigger(player, 'dismount')

        local mountedPlayer =
        {
            getMountState = function() return 1 end,
            setMountState = record(calls, 'mountedSetMountState'),
            sendMessage = record(calls, 'mountedSendMessage'),
        }
        loadCommand('mount', worldManager).onTrigger(mountedPlayer, 'goobbue')

        assert(findCall(calls, 'setClassJob') == nil, 'unknown job must not mutate')
        assert(findCall(calls, 'setMaxHP') == nil, 'invalid or missing setmaxhp target must not mutate')
        assert(findCall(calls, 'setMaxMP') == nil, 'invalid setmaxmp must not mutate')
        assert(findCall(calls, 'setMountState') == nil, 'invalid mount requests must not mutate')
        assert(findCall(calls, 'mountedSetMountState') == nil,
            'mount switching must require a dismount first')
    end)

    it('dispatches player tools through the real Lua host', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = 0x100, gmLevel = 3, mainSkill = 3 })
        assert(player:login().succeeded, 'player-tools login should succeed')

        local jobResult = player:sendChat('!setjob warrior')
        assert(jobResult.succeeded, 'setjob dispatch should succeed')
        assert(findByOpcode(jobResult.clientSends, 0x01A4) ~= nil,
            'setjob should emit SetCurrentJob')

        local hpResult = player:sendChat('!setmaxhp 3210')
        assert(hpResult.succeeded, 'setmaxhp dispatch should succeed')
        assert(player.hp == 3210 and player.hpMax == 3210,
            'setmaxhp should set current and maximum HP')

        local mpResult = player:sendChat('!setmaxmp 654')
        assert(mpResult.succeeded, 'setmaxmp dispatch should succeed')
        assert(player.mp == 654, 'setmaxmp should restore current MP to the new maximum')

        local mountResult = player:sendChat('!mount chocobo')
        assert(mountResult.succeeded, 'chocobo mount dispatch should succeed')
        local hasChocobo = findByOpcode(mountResult.clientSends, 0x0199)
        assert(hasChocobo ~= nil and hasChocobo.payload[1] == 1,
            'GM chocobo mount should advertise temporary client entitlement')
        assert(findByOpcode(mountResult.clientSends, 0x0197) ~= nil,
            'GM chocobo mount should emit its appearance')
        assert(opcodeIndex(mountResult.clientSends, 0x0199)
            < opcodeIndex(mountResult.clientSends, 0x0197),
            'chocobo entitlement should precede its appearance')
        assert(opcodeIndex(mountResult.clientSends, 0x0197)
            < opcodeIndex(mountResult.clientSends, 0x00D0)
            and opcodeIndex(mountResult.clientSends, 0x00D0)
            < opcodeIndex(mountResult.clientSends, 0x0134),
            'native speed should follow appearance and precede mounted state')
        local chocoboState = findByOpcode(mountResult.clientSends, 0x0134)
        assert(chocoboState ~= nil
            and chocoboState.payload[1] == 15,
            'GM chocobo mount should emit mounted state')
        assert(opcodeIndex(mountResult.clientSends, 0x0134)
            < opcodeIndex(mountResult.clientSends, 0x013C)
            and opcodeIndex(mountResult.clientSends, 0x013C)
            < opcodeIndex(mountResult.clientSends, 0x0139),
            'GM chocobo mount should emit the player state animation trio')

        local dismountResult = player:sendChat('!mount dismount')
        assert(dismountResult.succeeded, 'dismount dispatch should succeed')
        local revokeChocobo = findByOpcode(dismountResult.clientSends, 0x0199)
        assert(revokeChocobo ~= nil and revokeChocobo.payload[1] == 0,
            'GM dismount should revoke temporary chocobo entitlement')
        assert(opcodeIndex(dismountResult.clientSends, 0x0134)
            < opcodeIndex(dismountResult.clientSends, 0x013C)
            and opcodeIndex(dismountResult.clientSends, 0x013C)
            < opcodeIndex(dismountResult.clientSends, 0x0139),
            'GM chocobo dismount should emit the player state animation trio')

        local goobbueResult = player:sendChat('!mount goobbue')
        assert(goobbueResult.succeeded, 'goobbue mount dispatch should succeed')
        local hasGoobbue = findByOpcode(goobbueResult.clientSends, 0x01A1)
        assert(hasGoobbue ~= nil and hasGoobbue.payload[1] == 1,
            'GM goobbue mount should advertise temporary client entitlement')
        assert(findByOpcode(goobbueResult.clientSends, 0x01A0) ~= nil,
            'GM goobbue mount should emit its appearance')
        assert(opcodeIndex(goobbueResult.clientSends, 0x01A1)
            < opcodeIndex(goobbueResult.clientSends, 0x01A0),
            'goobbue entitlement should precede its appearance')
        local goobbueState = findByOpcode(goobbueResult.clientSends, 0x0134)
        assert(goobbueState ~= nil
            and goobbueState.payload[1] == 15,
            'GM goobbue mount should emit mounted state')
        assert(opcodeIndex(goobbueResult.clientSends, 0x0134)
            < opcodeIndex(goobbueResult.clientSends, 0x013C)
            and opcodeIndex(goobbueResult.clientSends, 0x013C)
            < opcodeIndex(goobbueResult.clientSends, 0x0139),
            'GM goobbue mount should emit the player state animation trio')

        local goobbueDismount = player:sendChat('!mount dismount')
        assert(goobbueDismount.succeeded, 'goobbue dismount dispatch should succeed')
        local revokeGoobbue = findByOpcode(goobbueDismount.clientSends, 0x01A1)
        assert(revokeGoobbue ~= nil and revokeGoobbue.payload[1] == 0,
            'GM dismount should revoke temporary goobbue entitlement')
        assert(opcodeIndex(goobbueDismount.clientSends, 0x0134)
            < opcodeIndex(goobbueDismount.clientSends, 0x013C)
            and opcodeIndex(goobbueDismount.clientSends, 0x013C)
            < opcodeIndex(goobbueDismount.clientSends, 0x0139),
            'GM goobbue dismount should emit the player state animation trio')
    end)
end)
