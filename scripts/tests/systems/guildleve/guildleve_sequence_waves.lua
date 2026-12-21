-----------------------------------
-- Spec: Guildleve Sequence Waves
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/modifier.lua')
dofile('scripts/enum/mob_modifier.lua')
dofile('scripts/enum/actor_state.lua')

describe('guildleve sequence waves', function()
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

    -- Guildleve 10842: three packs, each released once the one before it is defeated.
    local function data()
        local stages = { { 60842000, 60842001, 60842002, 60842003 }, { 60842004, 60842005 }, { 60842006, 60842007 } }
        return { guildleveId = 10842, stages = stages, spawnIds = stages[1], markerIds = { 60842008, 60842009, 60842010 } }
    end

    it('opens with the first pack and the three circle anchors', function()
        local d = data()
        local run = newRun(d)
        run.create()
        assert(spawned(run, d.stages[1]) and spawned(run, d.markerIds))
        assert(noneSpawned(run, d.stages[2]) and noneSpawned(run, d.stages[3]))
    end)

    it('releases the packs in order as each one falls', function()
        local d = data()
        local run = newRun(d)
        run.create()
        run.update(1)
        run.killAll({ d.stages[1][1], d.stages[1][2], d.stages[1][3] })
        run.update(2)
        assert(noneSpawned(run, d.stages[2]))
        run.kill(d.stages[1][4])
        run.update(3)
        assert(spawned(run, d.stages[2]) and noneSpawned(run, d.stages[3]))
        run.update(4)
        run.killAll(d.stages[2])
        run.update(5)
        assert(spawned(run, d.stages[3]))
    end)
end)
