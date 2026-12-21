-----------------------------------
-- Spec: Guildleve Flee Runner
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/modifier.lua')
dofile('scripts/enum/mob_modifier.lua')
dofile('scripts/enum/actor_state.lua')

describe('guildleve flee runner', function()
    local globals = { 'getGuildleveData', 'getWorldManager', 'getWorldMaster', 'sendSignal' }
    local originals
    local originalGetById
    local originalRandom
    local nextRun = 300

    -- A world whose spawned mobs sit at x = spawn id. A defeated mob leaves getMobs.
    local function newRun(data)
        local world = { mobs = {}, order = {}, messages = {}, markers = {}, despawned = {}, signals = {}, nextActor = 1000 }
        local isMarker = {}
        for _, id in ipairs(data.markerIds) do
            isMarker[id] = true
        end

        local function newMob(id)
            world.nextActor = world.nextActor + 1
            local mob =
            {
                actorId = world.nextActor,
                spawnId = id,
                hostile = not isMarker[id],
                hp = 100,
                hpMax = 100,
                positionX = id,
                positionY = 0,
                positionZ = 0,
                alive = true,
                mods = {},
                mobMods = {},
                moves = {},
                engaged = 0,
                attackable = true,
                targetable = true,
            }
            function mob:setMod(key, value) self.mods[key] = value end
            function mob:setMobMod(key, value) self.mobMods[key] = value end
            function mob:setAttackable(value) self.attackable = value end
            function mob:setTargetable(value) self.targetable = value end
            function mob:clearEnmity() end
            function mob:engage() self.engaged = self.engaged + 1 end
            function mob:moveTo(x, y, z, rotation, state)
                self.moves[#self.moves + 1] = { x = x, y = y, z = z, rotation = rotation, state = state }
            end
            world.mobs[id] = mob
            world.order[#world.order + 1] = mob
            return mob
        end

        _G.getGuildleveData = function(id)
            assert(id == data.guildleveId)
            data.timeLimit = 30
            return data
        end
        _G.getWorldMaster = function() return { actorId = 1 } end
        _G.sendSignal = function(signal) world.signals[#world.signals + 1] = signal end
        _G.getWorldManager = function()
            return
            {
                spawnBattleNpcById = function(_self, id)
                    assert(world.mobs[id] == nil, 'spawned twice: ' .. id)
                    return newMob(id)
                end,
                despawnActor = function(_self, actorId)
                    for _, mob in ipairs(world.order) do
                        if mob.actorId == actorId then
                            mob.alive = false
                            world.despawned[#world.despawned + 1] = mob.spawnId
                        end
                    end
                end,
            }
        end
        bahamut.guildleve.getById = function(id) return { guildleveId = id } end

        nextRun = nextRun + 1
        local guildleve =
        {
            guildleveId = data.guildleveId,
            startTime = 0,
            isCompleted = false,
            isFailed = false,
            aimsComplete = false,
            abandoned = 0,
            updateMarkers = function(_self, index, x, y, z)
                world.markers[#world.markers + 1] = { index = index, x = x, y = y, z = z }
            end,
            abandonGuildleve = function(self) self.abandoned = self.abandoned + 1 end,
            endGuildleve = function() end,
        }
        local player =
        {
            actorId = 5,
            getGuildleveDirector = function() return guildleve end,
            getServerTime = function() return 10 end,
            addDirector = function() end,
        }
        local director = { addMember = function() end, startContentGroup = function() end }
        local area =
        {
            runId = nextRun,
            runElapsedSeconds = 0,
            getMobs = function()
                local live = {}
                for _, mob in ipairs(world.order) do
                    if mob.alive and mob.hostile then
                        live[#live + 1] = mob
                    end
                end

                return live
            end,
            getAllies = function()
                local allies = {}
                for _, mob in ipairs(world.order) do
                    if mob.alive and not mob.hostile then
                        allies[#allies + 1] = mob
                    end
                end

                return allies
            end,
            sendGameMessage = function(_self, _owner, messageId)
                world.messages[#world.messages + 1] = messageId
            end,
        }

        _G.GuildleveContent = GuildleveContent
        local env = setmetatable({}, { __index = _G })
        local chunk = assert(loadfile('scripts/guildleves/content/Battlecraft.lua'))
        setfenv(chunk, env)
        local content = chunk()
        local run = { world = world, guildleve = guildleve, area = area }
        function run.create() content.onCreate(player, area, director) end
        function run.update(seconds)
            area.runElapsedSeconds = seconds
            content.onUpdate(player, area, director)
        end
        function run.kill(id) world.mobs[id].alive = false end
        function run.killAll(ids)
            for _, id in ipairs(ids) do
                run.kill(id)
            end
        end
        return run
    end

    local function count(list, value)
        local total = 0
        for _, entry in ipairs(list) do
            if entry == value then
                total = total + 1
            end
        end

        return total
    end

    local function spawned(run, ids)
        for _, id in ipairs(ids) do
            if run.world.mobs[id] == nil then
                return false
            end
        end

        return true
    end

    local function noneSpawned(run, ids)
        for _, id in ipairs(ids) do
            if run.world.mobs[id] ~= nil then
                return false
            end
        end

        return true
    end

    before_each(function()
        originals = {}
        for _, name in ipairs(globals) do
            originals[name] = rawget(_G, name)
        end

        originalRandom = math.random
        bahamut.guildleve = bahamut.guildleve or {}
        if GuildleveContent == nil or bahamut.guildleve.seatOwner == nil then
            dofile('scripts/globals/guildleve.lua')
        end

        originalGetById = bahamut.guildleve.getById
    end)

    after_each(function()
        for _, name in ipairs(globals) do
            _G[name] = originals[name]
        end

        bahamut.guildleve.getById = originalGetById
        math.random = originalRandom
    end)

    local ENEMY_APPEARS = 50045
    local ENEMY_FLEES = 50048

    -- Guildleve 11684: the pack leader flees once five of the pack have fallen and its HP is at
    -- half, and the adds arrive at the second circle when its route ends at the ordinary speed.
    local function data()
        local stages = { { 61684000, 61684001, 61684002, 61684003, 61684004, 61684005 }, { 61684006, 61684007 } }
        return
        {
            guildleveId = 11684,
            stages = stages,
            runner =
            {
                battleNpcId = 61684003,
                fleeAt = 5,
                hpAtMost = 50,
                speedMultiplier = 1,
                path =
                {
                    { x = -1009.737, y = 90.489, z = 222.743 },
                    { x = -1009.258, y = 90.585, z = 220.549 },
                    { x = -1009.841, y = 90.115, z = 218.333 },
                    { x = -1010.442, y = 90.001, z = 216.098 },
                    { x = -1012.139, y = 89.763, z = 213.428 },
                    { x = -1012.008, y = 89.418, z = 211.438 },
                    { x = -1011.321, y = 89.615, z = 209.252 },
                    { x = -1010.637, y = 89.630, z = 207.064 },
                    { x = -1009.875, y = 89.395, z = 204.661 },
                    { x = -1009.051, y = 88.969, z = 202.523 },
                    { x = -1008.029, y = 88.633, z = 200.221 },
                    { x = -1006.883, y = 88.563, z = 198.310 },
                    { x = -1006.066, y = 88.592, z = 197.334 },
                    { x = -1004.949, y = 88.655, z = 198.220 },
                    { x = -1002.997, y = 88.701, z = 199.816 },
                    { x = -1001.315, y = 88.923, z = 201.369 },
                    { x = -999.193,  y = 88.993, z = 201.743 },
                    { x = -996.935,  y = 89.054, z = 201.351 },
                    { x = -994.783,  y = 89.353, z = 202.242 },
                    { x = -992.563,  y = 89.488, z = 202.132 },
                    { x = -990.976,  y = 89.905, z = 203.640 },
                    { x = -990.771,  y = 90.318, z = 205.148 },
                    { x = -989.035,  y = 90.309, z = 205.090 },
                    { x = -986.722,  y = 90.409, z = 205.034 },
                    { x = -984.455,  y = 90.506, z = 205.039 },
                    { x = -981.942,  y = 90.373, z = 204.640 },
                    { x = -979.702,  y = 90.294, z = 204.281 },
                    { x = -977.203,  y = 90.120, z = 203.954 },
                    { x = -974.926,  y = 89.932, z = 203.692 },
                    { x = -972.667,  y = 89.669, z = 203.308 },
                    { x = -970.345,  y = 89.212, z = 202.366 },
                    { x = -968.160,  y = 88.866, z = 201.677 },
                },
                stage = 2,
                marker = 2,
            },
            spawnIds = stages[1],
            markerIds = { 61684008, 61684009, 61684010 },
        }
    end

    local function others(d)
        local list = {}
        for _, id in ipairs(d.stages[1]) do
            if id ~= d.runner.battleNpcId then
                list[#list + 1] = id
            end
        end

        return list
    end

    local function started()
        local d = data()
        local run = newRun(d)
        run.create()
        run.update(0)
        return run, d
    end

    it('holds the leader while it is healthy and the pack stands', function()
        local run, d = started()
        run.update(1)
        assert(count(run.world.messages, ENEMY_FLEES) == 0)
        assert(noneSpawned(run, d.stages[2]))
    end)

    it('holds the leader at half HP while the pack stands', function()
        local run, d = started()
        run.world.mobs[d.runner.battleNpcId].hp = 50
        run.update(1)
        assert(count(run.world.messages, ENEMY_FLEES) == 0)
        local pack = others(d)
        run.killAll({ pack[1], pack[2], pack[3], pack[4] })
        run.update(2)
        assert(count(run.world.messages, ENEMY_FLEES) == 0)
        run.kill(pack[5])
        run.update(3)
        assert(count(run.world.messages, ENEMY_FLEES) == 1)
    end)

    it('waits for half HP after five defeats of the pack', function()
        local run, d = started()
        run.killAll(others(d))
        run.update(1)
        assert(count(run.world.messages, ENEMY_FLEES) == 0)
        run.world.mobs[d.runner.battleNpcId].hp = 50
        run.update(2)
        assert(count(run.world.messages, ENEMY_FLEES) == 1)
    end)

    it('runs the route, then brings the adds and moves the circle to the second anchor', function()
        local run, d = started()
        local runner = run.world.mobs[d.runner.battleNpcId]
        run.killAll(others(d))
        runner.hp = 50
        run.update(1)
        for second = 2, 60 do
            run.update(second)
        end

        local last, finish = runner.moves[#runner.moves], d.runner.path[#d.runner.path]
        assert(last.x == finish.x and last.z == finish.z)
        assert(spawned(run, d.stages[2]))
        assert(count(run.world.messages, ENEMY_APPEARS) == 1)
        local marker = run.world.markers[#run.world.markers]
        assert(marker.index == 0 and marker.x == d.markerIds[2])
    end)

    local function last(run, index)
        local found
        for _, marker in ipairs(run.world.markers) do
            if marker.index == index then
                found = marker
            end
        end

        return found
    end

    it('shows the circles of standing stages and hides the cleared ones', function()
        local d = data()
        d.stageMarkers = { 1, 2 }
        local run = newRun(d)
        run.create()
        run.update(0)
        -- Only the first stage stands, so the second and third circles hide.
        assert(last(run, 1).x == 0 and last(run, 2).x == 0 and last(run, 0) == nil)
        local runner = run.world.mobs[d.runner.battleNpcId]
        run.killAll(others(d))
        runner.hp = 50
        for second = 1, 60 do
            run.update(second)
        end

        assert(spawned(run, d.stages[2]))
        assert(last(run, 1).x == d.markerIds[2])
        -- The released stage keeps its own circle. Circle 0 never moves to the runner's marker.
        assert(last(run, 0) == nil)
        run.kill(d.runner.battleNpcId)
        run.update(61)
        assert(last(run, 0).x == 0 and last(run, 1).x == d.markerIds[2])
    end)
end)
