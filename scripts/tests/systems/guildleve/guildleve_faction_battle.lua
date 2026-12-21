-----------------------------------
-- Spec: Guildleve Faction Battle
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/modifier.lua')
dofile('scripts/enum/mob_modifier.lua')
dofile('scripts/enum/actor_state.lua')

describe('guildleve faction battle', function()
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

    local ENEMY_FLEES = 50048

    -- Guildleve 1015: the opening scout flees after two defeats and the main force waits at
    -- the second circle. The route here is the head of the authored one.
    local function data()
        local stages = { { 64015000, 64015001, 64015002 }, { 64015003, 64015004, 64015005, 64015006, 64015007 } }
        return
        {
            guildleveId = 1015,
            factionId = 1,
            factionCreditReward = 10,
            stages = stages,
            runner =
            {
                battleNpcId = 64015000,
                fleeAt = 2,
                speedMultiplier = 2.5,
                path =
                {
                    { x = -1021.402, y = 16.021, z = -2375.262 },
                    { x = -1022.669, y = 15.792, z = -2380.195 },
                    { x = -1023.628, y = 15.890, z = -2384.843 },
                },
                stage = 2,
                marker = 2,
            },
            spawnIds = stages[1],
            markerIds = { 64015008, 64015009, 64015010 },
        }
    end

    local function scouts(d)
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

    it('opens with the scouts only', function()
        local run, d = started()
        assert(spawned(run, d.stages[1]) and noneSpawned(run, d.stages[2]))
    end)

    it('keeps the scout in place after one defeat and flees it after two', function()
        local run, d = started()
        local others = scouts(d)
        run.kill(others[1])
        run.update(1)
        assert(count(run.world.messages, ENEMY_FLEES) == 0)
        run.kill(others[2])
        run.update(2)
        assert(count(run.world.messages, ENEMY_FLEES) == 1)
    end)

    it('walks 7.5 yalms a second and releases the main force at the route end', function()
        local run, d = started()
        local runner = run.world.mobs[d.runner.battleNpcId]
        run.killAll(scouts(d))
        run.update(1)
        run.update(2)
        local first, start = runner.moves[#runner.moves], d.runner.path[1]
        local moved = math.sqrt((first.x - start.x) ^ 2 + (first.y - start.y) ^ 2 + (first.z - start.z) ^ 2)
        assert(moved > 5 and moved <= 7.5 + 1e-6)
        assert(noneSpawned(run, d.stages[2]))
        run.update(3)
        local finish = d.runner.path[#d.runner.path]
        assert(runner.moves[#runner.moves].x == finish.x)
        assert(spawned(run, d.stages[2]))
    end)
end)
