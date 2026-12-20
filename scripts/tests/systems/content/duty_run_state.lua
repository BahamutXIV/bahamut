-----------------------------------
-- Spec: Duty Run State
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/game_message.lua')

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

-- Forever_Taken is the smallest direct duty: one entry-line latch per run.
describe('direct duty run state', function()
    local function newWorld()
        return { messageType = bahamut.messageType, gameMessage = bahamut.gameMessage }
    end

    -- Duties loaded with one world share its bahamut.content tables, as
    -- reloaded chunks do in the server.
    local function loadDuty(path, world)
        local env = {}
        env._G = env
        for _, name in ipairs({ 'pairs', 'ipairs', 'type', 'math', 'error', 'setmetatable', 'rawget', 'rawset' }) do
            env[name] = _G[name]
        end

        env.bahamut = world or newWorld()
        env.bahamut.utils = { hasLivePosition = function() return true end }
        env.getWorldMaster = function() return { actorId = 1 } end

        local chunk = assert(loadfile(path or 'scripts/instances/quests/Merchants_Ward/Forever_Taken.lua'))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        return chunk()
    end

    local roster = { actorId = 0x100 }
    local starter =
    {
        actorId = 0x100,
        getSNpcActorClassId = function() return 1 end,
        getSNpcNickname = function() return 'companion' end,
    }
    local director = { addMember = function() end, startContentGroup = function() end }

    local function newArea(runId)
        local area = { runId = runId, messages = {} }
        area.spawnActor = function() return nil end
        area.getPlayers = function()
            local done = false
            return function()
                if done then return nil end

                done = true
                return roster
            end
        end
        area.sendGameMessage = function(self, _owner, id) self.messages[#self.messages + 1] = id end
        return area
    end

    it('keeps separate state for two areas of one starter', function()
        local duty = loadDuty()
        local older, newer = newArea(1), newArea(2)
        duty.onCreate(starter, older, director)
        duty.onCreate(starter, newer, director)

        duty.onUpdate(starter, older)
        duty.onUpdate(starter, older)
        assert(#older.messages == 0, 'a superseded area has no run and announces nothing')
        assert(#newer.messages == 0, 'the older area writes nothing into the newer area')

        duty.onUpdate(starter, newer)
        duty.onUpdate(starter, newer)
        assert(#newer.messages == 1,
            'the older area tick must not spend the newer run entry line, got ' .. #newer.messages)
    end)

    it('keeps a run of another duty independent', function()
        local world = newWorld()
        local forever = loadDuty(nil, world)
        local lordErrant = loadDuty('scripts/instances/quests/Uldah/Lord_Errant.lua', world)
        local first, second = newArea(1), newArea(2)
        forever.onCreate(starter, first, director)
        lordErrant.onCreate(starter, second, director)

        forever.onUpdate(starter, first)
        lordErrant.onUpdate(starter, second)
        assert(#first.messages == 1, 'a newer run of another duty must not supersede this one')
        assert(#second.messages == 1, 'the newer duty runs on its own state')
    end)

    it('clears the entry of a superseded area on destroy', function()
        local world = newWorld()
        local duty = loadDuty(nil, world)
        local older, newer = newArea(1), newArea(2)
        duty.onCreate(starter, older, director)
        duty.onCreate(starter, newer, director)
        assert(world.content.runs[1] ~= nil and world.content.runs[2] ~= nil)

        duty.onDestroy(starter, older, director)
        assert(world.content.runs[1] == nil, 'the superseded run is cleared')
        assert(world.content.runs[2] ~= nil, 'the newer run stays')

        duty.onUpdate(starter, newer)
        assert(#newer.messages == 1, 'the newer run still ticks after the older destroy')

        duty.onDestroy(starter, newer, director)
        assert(world.content.runs[2] == nil, 'the newer run is cleared')
        assert(next(world.content.newest['SimpleContentMan30401']) == nil, 'the owner entry is released')
    end)

    it('ends only the run its area began', function()
        local duty = loadDuty()
        local older, newer = newArea(1), newArea(2)
        duty.onCreate(starter, older, director)
        duty.onCreate(starter, newer, director)

        duty.onAbort(starter, older, director)
        duty.onUpdate(starter, older)
        assert(#older.messages == 0, 'an aborted run no longer announces')

        duty.onUpdate(starter, newer)
        assert(#newer.messages == 1, 'the newer run survives the older abort, got ' .. #newer.messages)
    end)
end)
