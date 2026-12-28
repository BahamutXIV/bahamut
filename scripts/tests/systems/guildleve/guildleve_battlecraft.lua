-----------------------------------
-- Spec: Guildleve Battlecraft Content
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/modifier.lua')
dofile('scripts/enum/mob_modifier.lua')
dofile('scripts/enum/actor_state.lua')

describe('guildleve battlecraft content', function()
    local globals = { 'getGuildleveData', 'getWorldManager', 'getWorldMaster', 'sendSignal' }
    local originals
    local originalGetById
    local originalRandom
    local nextRun = 100

    local ENEMY_APPEARS = 50045
    local ENEMY_FLEES = 50048
    local TRUE_FORM = 50049

    -- A world with spawned mobs. A defeated or despawned mob leaves getMobs.
    local function newRun(data, spawnIds, markerIds)
        local world = { mobs = {}, order = {}, messages = {}, operands = {}, toasts = {}, markers = {}, despawned = {}, signals = {}, points = {}, nextActor = 1000 }
        local function newMob(id, hostile)
            world.nextActor = world.nextActor + 1
            local mob =
            {
                actorId = world.nextActor,
                spawnId = id,
                hostile = hostile,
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
                -- A hidden mob is spawned but not yet listed by the native roster.
                hidden = world.hideNew == true,
            }
            function mob:setMod(key, value) self.mods[key] = value end
            function mob:setMobMod(key, value) self.mobMods[key] = value end
            function mob:setAttackable(value) self.attackable = value end
            function mob:setTargetable(value) self.targetable = value end
            function mob:clearEnmity() end
            function mob:engage(target)
                self.engaged = self.engaged + 1
                self.target = target
            end
            function mob:isEngaged() return self.engaged > 0 end
            function mob:moveTo(x, y, z, rotation, state)
                self.moves[#self.moves + 1] = { x = x, y = y, z = z, rotation = rotation, state = state }
            end
            world.mobs[id] = mob
            world.order[#world.order + 1] = mob
            return mob
        end

        -- Circle anchors and allies are friendly actors.
        local isMarker = {}
        for _, id in ipairs(markerIds) do
            isMarker[id] = true
        end

        for _, ally in ipairs(data.allies or {}) do
            isMarker[ally.battleNpcId] = true
        end

        _G.getGuildleveData = function(id)
            assert(id == 777)
            data.timeLimit = 30
            return data
        end
        _G.getWorldMaster = function() return { actorId = 1 } end
        _G.sendSignal = function(signal) world.signals[#world.signals + 1] = signal end
        _G.getWorldManager = function()
            return
            {
                spawnBattleNpcById = function(_self, id)
                    -- A repeating add spawns its ambient IDs again once they have fallen.
                    assert(world.mobs[id] == nil or not world.mobs[id].alive, 'spawned twice: ' .. id)
                    return newMob(id, not isMarker[id])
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
        bahamut.guildleve.getById = function(id)
            return { guildleveId = id, directorClassPath = data.directorClassPath }
        end

        nextRun = nextRun + 1
        local guildleve =
        {
            guildleveId = 777,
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
            credits = {},
            updateAimNumNow = function(self, index, value)
                self.credits[#self.credits + 1] = { index = index, value = value }
            end,
            work = {},
            updateWork = function(self, kind, first, second)
                self.work[#self.work + 1] = { kind, first, second }
            end,
        }
        local player =
        {
            actorId = 5,
            getGuildleveDirector = function() return guildleve end,
            getServerTime = function() return 10 end,
            addDirector = function() end,
            sendUserData = function(_self, kind, _sender, _text, textId, operand)
                assert(kind == 'attention')
                world.toasts[#world.toasts + 1] = { textId, operand }
            end,
        }
        local members, grouped = {}, 0
        local director =
        {
            addMember = function(_self, member) members[#members + 1] = member end,
            startContentGroup = function() grouped = grouped + 1 end,
        }
        local area =
        {
            runId = nextRun,
            runElapsedSeconds = 0,
            getMobs = function()
                local live = {}
                for _, mob in ipairs(world.order) do
                    if mob.alive and mob.hostile and not mob.hidden then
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
            sendGameMessage = function(_self, _owner, messageId, _messageType, operand)
                world.messages[#world.messages + 1] = messageId
                world.operands[messageId] = operand
            end,
            getPlayers = function() return { player } end,
            -- An examined point is a populace actor outside the battle roster.
            spawnActor = function(_self, classId, name, x, y, z)
                world.nextActor = world.nextActor + 1
                local actor = { actorId = world.nextActor, classId = classId, name = name, x = x, y = y, z = z }
                world.points[#world.points + 1] = actor
                return actor
            end,
        }

        _G.GuildleveContent = GuildleveContent
        local env = setmetatable({}, { __index = _G })
        local chunk = assert(loadfile('scripts/guildleves/content/Battlecraft.lua'))
        setfenv(chunk, env)
        local content = chunk()
        -- onCreate reads the roster from the placement data.
        data.spawnIds, data.markerIds = spawnIds, markerIds
        local run =
        {
            world = world,
            guildleve = guildleve,
            player = player,
            director = director,
            area = area,
            content = content,
            members = members,
            grouped = function() return grouped end,
        }
        function run.create() content.onCreate(player, area, director) end
        function run.update(seconds)
            if seconds ~= nil then
                area.runElapsedSeconds = seconds
            end

            content.onUpdate(player, area, director)
        end
        function run.kill(id) world.mobs[id].alive = false end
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

    describe('staged waves', function()
        local function staged()
            return newRun({ stages = { { 1, 2 }, { 3 }, { 4 } } }, { 1, 2 }, { 11, 12, 13 })
        end

        it('spawns the first stage and the anchors, then seats the content group', function()
            local run = staged()
            run.create()
            assert(run.world.mobs[1] ~= nil and run.world.mobs[2] ~= nil)
            assert(run.world.mobs[3] == nil and run.world.mobs[4] == nil)
            assert(run.world.mobs[11] ~= nil and run.world.mobs[13] ~= nil)
            assert(run.grouped() == 1)
        end)

        it('releases each stage only once the one before it is defeated', function()
            local run = staged()
            run.create()
            run.update(1)
            run.kill(1)
            run.update(2)
            assert(run.world.mobs[3] == nil)
            run.kill(2)
            run.update(3)
            assert(run.world.mobs[3] ~= nil and run.world.mobs[4] == nil)
            run.update(4)
            run.kill(3)
            run.update(5)
            assert(run.world.mobs[4] ~= nil)
        end)

        it('counts a spawn killed before any update listed it', function()
            local run = staged()
            run.create()
            run.world.mobs[1].alive = false
            run.world.mobs[2].alive = false
            -- The first update runs after the spawns, so both read as defeated.
            run.update(1)
            assert(run.world.mobs[3] ~= nil)
        end)

        it('counts a released spawn killed before the next update listed it', function()
            local run = staged()
            run.create()
            run.update(1)
            run.kill(1)
            run.kill(2)
            run.update(2)
            assert(run.world.mobs[3] ~= nil)
            run.world.mobs[3].alive = false
            run.update(3)
            assert(run.world.mobs[4] ~= nil)
        end)

        it('does not count a spawn made in the same update as defeated', function()
            local run = staged()
            run.create()
            run.update(1)
            run.kill(1)
            run.kill(2)
            -- A spawn the native side has not listed yet must not clear its stage.
            run.world.hideNew = true
            run.update(2)
            assert(run.world.mobs[3] ~= nil and run.world.mobs[4] == nil)
        end)

        it('leaves the result to the battle route', function()
            local run = staged()
            run.create()
            run.update(1)
            run.guildleve.aimsComplete = true
            run.update(2)
            assert(run.world.signals[1] == 'battleComplete')
        end)
    end)

    describe('flee runner', function()
        local function runnerData()
            return
            {
                stages = { { 1, 2 }, { 3 } },
                runner =
                {
                    battleNpcId = 2,
                    fleeAt = 1,
                    speedMultiplier = 2,
                    path = { { x = 0, y = 0, z = 0 }, { x = 0, y = 0, z = 12 }, { x = 0, y = 6, z = 12 + 12 } },
                    stage = 2,
                    marker = 3,
                },
            }
        end

        local function started()
            local run = newRun(runnerData(), { 1, 2 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            return run
        end

        it('waits for the defeat total before the runner flees', function()
            local run = started()
            run.update(1)
            assert(#run.world.mobs[2].moves == 0 and run.world.mobs[2].mods[bahamut.modifier.MINIMUM_HP_LOCK] == nil)
            assert(count(run.world.messages, ENEMY_FLEES) == 0)
        end)

        it('protects the runner, announces the flee and walks the route at the scaled speed', function()
            local run = started()
            local runner = run.world.mobs[2]
            run.kill(1)
            run.update(1)
            assert(count(run.world.messages, ENEMY_FLEES) == 1)
            assert(runner.mods[bahamut.modifier.MINIMUM_HP_LOCK] == 1)
            assert(runner.mobMods[bahamut.mobModifier.NO_AUTO_ATTACK] == 1 and runner.mobMods[bahamut.mobModifier.NO_MOVE] == 1)
            assert(runner.attackable == false and runner.targetable == false)
            run.update(2)
            -- Base speed 3 yalms per second times the multiplier 2.
            local step = runner.moves[#runner.moves]
            assert(math.abs(step.z - 6) < 1e-6 and step.x == 0 and step.state == bahamut.actorState.ACTIVE)
            assert(run.world.mobs[3] == nil)
        end)

        it('releases the runner and the next stage when the route ends', function()
            local run = started()
            local runner = run.world.mobs[2]
            run.kill(1)
            run.update(1)
            for second = 2, 8 do
                run.update(second)
            end

            local last = runner.moves[#runner.moves]
            assert(last.z == 24 and last.y == 6)
            assert(run.world.mobs[3] ~= nil)
            assert(runner.mods[bahamut.modifier.MINIMUM_HP_LOCK] == 0)
            assert(runner.attackable == true and runner.targetable == true and runner.engaged == 1)
            assert(count(run.world.messages, ENEMY_APPEARS) == 1)
            -- The circle moves to the third anchor.
            assert(#run.world.markers == 1)
            local marker = run.world.markers[1]
            assert(marker.index == 0 and marker.x == 13)
        end)

        it('caps one step so a late tick cannot teleport the runner', function()
            local run = started()
            run.kill(1)
            run.update(1)
            run.update(60)
            local step = run.world.mobs[2].moves[#run.world.mobs[2].moves]
            assert(math.abs(step.z - 6) < 1e-6)
        end)

        it('flees at the HP threshold only once the defeat condition holds', function()
            local data = runnerData()
            data.runner.fleeAt = 2
            data.runner.hpAtMost = 50
            local run = newRun(data, { 1, 2 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.world.mobs[2].hp = 50
            run.update(1)
            assert(count(run.world.messages, ENEMY_FLEES) == 0)
            run.world.mobs[2].hp = 100
            run.kill(1)
            run.update(2)
            assert(count(run.world.messages, ENEMY_FLEES) == 0)
            run.world.mobs[2].hp = 50
            run.update(3)
            assert(count(run.world.messages, ENEMY_FLEES) == 1)
        end)

        it('flees when it is the last live mob before the release stage', function()
            local data = runnerData()
            data.runner.fleeAt = 5
            local run = newRun(data, { 1, 2 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.world.mobs[1].alive = false
            run.update(1)
            assert(count(run.world.messages, ENEMY_FLEES) == 1)
        end)

        it('releases the next stage by the clear when the runner fell first', function()
            local data = runnerData()
            data.runner.fleeAt = 2
            local run = newRun(data, { 1, 2 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.update(1)
            run.kill(2)
            run.update(2)
            assert(run.world.mobs[3] == nil)
            run.kill(1)
            run.update(3)
            assert(run.world.mobs[3] ~= nil)
            assert(count(run.world.messages, ENEMY_FLEES) == 0)
        end)

        it('releases the runner in place when its route is unusable', function()
            local data = runnerData()
            data.runner.path = {}
            local run = newRun(data, { 1, 2 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.kill(1)
            run.update(1)
            assert(run.world.mobs[3] ~= nil and count(run.world.messages, ENEMY_FLEES) == 1)
            assert(#run.world.mobs[2].moves == 0 and run.world.mobs[2].targetable == true)
        end)
    end)

    -- Each update reads the last marker call per circle.
    local function lastMarker(run, index)
        local found
        for _, marker in ipairs(run.world.markers) do
            if marker.index == index then
                found = marker
            end
        end

        return found
    end

    describe('runner trigger shapes', function()
        local route = { { x = 0, y = 0, z = 0 }, { x = 0, y = 0, z = 1 } }

        -- 10884: a lone leader that flees on HP alone, with no defeat count.
        it('flees a lone leader at half HP with no defeat needed', function()
            local data =
            {
                stages = { { 1 }, { 2, 3 } },
                stageMarkers = { 1, 2 },
                runner = { battleNpcId = 1, fleeAt = 0, hpAtMost = 50, speedMultiplier = 1, path = route, stage = 2, marker = 2 },
            }
            local run = newRun(data, { 1 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.update(1)
            assert(count(run.world.messages, ENEMY_FLEES) == 0)
            run.world.mobs[1].hp = 50
            run.update(2)
            assert(count(run.world.messages, ENEMY_FLEES) == 1)
            run.update(3)
            assert(run.world.mobs[2] ~= nil and run.world.mobs[3] ~= nil)
        end)

        -- 10885: the fourth of a pack flees at half HP once three of the pack have fallen.
        local function packData()
            return
            {
                stages = { { 1, 2, 3, 4 }, { 5, 6 }, { 7, 8 } },
                stageMarkers = { 1, 2, 3 },
                runner = { battleNpcId = 4, fleeAt = 3, hpAtMost = 50, speedMultiplier = 1, path = route, stage = 2, marker = 2 },
            }
        end

        it('needs both the defeat count and the HP threshold', function()
            local run = newRun(packData(), { 1, 2, 3, 4 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.world.mobs[4].hp = 50
            run.kill(1)
            run.kill(2)
            run.update(1)
            assert(count(run.world.messages, ENEMY_FLEES) == 0)
            run.kill(3)
            run.update(2)
            assert(count(run.world.messages, ENEMY_FLEES) == 1)
        end)

        it('holds a runner whose pack fell until its HP reaches the threshold', function()
            local run = newRun(packData(), { 1, 2, 3, 4 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.kill(1)
            run.kill(2)
            run.kill(3)
            run.update(1)
            assert(count(run.world.messages, ENEMY_FLEES) == 0)
            run.world.mobs[4].hp = 40
            run.update(2)
            assert(count(run.world.messages, ENEMY_FLEES) == 1)
        end)

        it('hides unreleased and cleared circles and shows each standing stage', function()
            local run = newRun(packData(), { 1, 2, 3, 4 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            assert(lastMarker(run, 0) == nil)
            assert(lastMarker(run, 1).x == 0 and lastMarker(run, 2).x == 0)
            run.kill(1)
            run.kill(2)
            run.kill(3)
            run.world.mobs[4].hp = 50
            run.update(1)
            run.update(2)
            assert(run.world.mobs[5] ~= nil)
            run.update(3)
            assert(lastMarker(run, 1).x == 12 and lastMarker(run, 0) == nil)
            run.kill(4)
            run.update(4)
            assert(lastMarker(run, 0).x == 0)
            run.kill(5)
            run.kill(6)
            run.update(5)
            assert(run.world.mobs[7] ~= nil)
            run.update(6)
            assert(lastMarker(run, 1).x == 0 and lastMarker(run, 2).x == 13)
        end)
    end)

    describe('two runners', function()
        local route = { { x = 0, y = 0, z = 0 }, { x = 0, y = 0, z = 1 } }
        local function twoData()
            return
            {
                stages = { { 1, 2, 3 }, { 4, 5 }, { 6 } },
                stageMarkers = { 1, 2, 3 },
                runners =
                {
                    { battleNpcId = 3, fleeAt = 2, speedMultiplier = 1, path = route, stage = 2, marker = 2 },
                    { battleNpcId = 5, fleeAt = 4, speedMultiplier = 1, path = route, stage = 3, marker = 3 },
                },
            }
        end

        it('flees each runner in turn and completes once both have fallen', function()
            local run = newRun(twoData(), { 1, 2, 3 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.kill(1)
            run.kill(2)
            run.update(1)
            assert(count(run.world.messages, ENEMY_FLEES) == 1)
            run.update(2)
            assert(run.world.mobs[4] ~= nil and run.world.mobs[5] ~= nil and run.world.mobs[6] == nil)
            run.update(3)
            assert(count(run.world.messages, ENEMY_FLEES) == 1)
            run.kill(3)
            run.kill(4)
            run.update(4)
            assert(count(run.world.messages, ENEMY_FLEES) == 2)
            run.update(5)
            assert(run.world.mobs[6] ~= nil)
            assert(count(run.world.messages, ENEMY_APPEARS) == 2)
            run.update(6)
            run.kill(5)
            run.kill(6)
            run.guildleve.aimsComplete = true
            run.update(7)
            assert(run.world.signals[#run.world.signals] == 'battleComplete')
        end)
    end)

    describe('called adds', function()
        local function addRule(fields)
            local rule =
            {
                ids = {},
                repeatIds = {},
                countIds = {},
                on = 'health',
                watch = 0,
                hpAtMost = 0,
                aim = 1,
                atLeast = 0,
                cooldown = 0,
                onDeath = false,
                holdCompletion = false,
            }
            for key, value in pairs(fields) do
                rule[key] = value
            end

            return rule
        end

        it('calls a health add once per cooldown and only while none of it stands', function()
            local data = { adds = { addRule({ ids = { 5 }, repeatIds = { 6 }, watch = 1, hpAtMost = 50, cooldown = 30 }) } }
            local run = newRun(data, { 1, 2 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            assert(run.world.mobs[5] == nil)
            run.world.mobs[1].hp = 50
            run.update(1)
            assert(run.world.mobs[5] ~= nil and count(run.world.messages, ENEMY_APPEARS) == 1)
            run.update(2)
            assert(count(run.world.messages, ENEMY_APPEARS) == 1)
            run.kill(5)
            run.update(20)
            assert(run.world.mobs[6] == nil and count(run.world.messages, ENEMY_APPEARS) == 1)
            run.update(31)
            assert(run.world.mobs[6] ~= nil and count(run.world.messages, ENEMY_APPEARS) == 2)
            run.update(70)
            assert(count(run.world.messages, ENEMY_APPEARS) == 2)
            run.kill(6)
            run.update(71)
            -- The fallen ambient add is removed and called again after the cooldown.
            assert(count(run.world.messages, ENEMY_APPEARS) == 3 and count(run.world.despawned, 6) == 1)
            assert(run.world.mobs[6].alive)
        end)

        it('calls an add once when the watched enemy falls before its threshold', function()
            local data = { adds = { addRule({ ids = { 5 }, watch = 1, hpAtMost = 50, onDeath = true }) } }
            local run = newRun(data, { 1, 2 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.kill(1)
            run.update(1)
            assert(run.world.mobs[5] ~= nil)
            run.kill(5)
            run.update(2)
            assert(count(run.world.messages, ENEMY_APPEARS) == 1)
        end)

        it('calls an add after the kill count of its aim', function()
            local data = { adds = { addRule({ ids = { 5 }, on = 'kills', countIds = { 1, 2 }, atLeast = 2 }) } }
            local run = newRun(data, { 1, 2 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.kill(1)
            run.update(1)
            assert(run.world.mobs[5] == nil)
            run.kill(2)
            run.update(2)
            assert(run.world.mobs[5] ~= nil)
        end)

        it('holds the completion until the summon called on the aims falls', function()
            local data = { adds = { addRule({ ids = { 9 }, on = 'aims', holdCompletion = true }) } }
            local run = newRun(data, { 1 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            assert(run.world.mobs[9] == nil)
            run.kill(1)
            run.guildleve.aimsComplete = true
            run.update(1)
            assert(run.world.mobs[9] ~= nil and #run.world.signals == 0)
            run.update(2)
            assert(#run.world.signals == 0)
            run.kill(9)
            run.update(3)
            assert(run.world.signals[1] == 'battleComplete')
        end)

        it('keeps marking released waves while a finished hunt waits on its summon', function()
            local data =
            {
                stages = { { 1 }, { 2 } },
                stageMarkers = { 1, 2 },
                adds = { addRule({ ids = { 9 }, on = 'aims', holdCompletion = true }) },
            }
            local run = newRun(data, { 1 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.kill(1)
            run.guildleve.aimsComplete = true
            run.update(1)
            assert(run.world.mobs[2] ~= nil and run.world.mobs[9] ~= nil)
            assert(lastMarker(run, 0).x == 0 and lastMarker(run, 1).x == 12)
        end)
    end)

    describe('allies', function()
        local function allyData()
            return { allies = { { battleNpcId = 4, failOnDeath = true, aim = 4, creditAfter = { 1 } } } }
        end

        it('spawns the ally and sends it at the nearest enemy', function()
            local run = newRun(allyData(), { 1 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            local ally = run.world.mobs[4]
            assert(ally ~= nil and not ally.hostile)
            assert(ally.engaged == 1 and ally.target == run.world.mobs[1])
            run.update(1)
            assert(ally.engaged == 1)
        end)

        it('credits the ally aim once the enemies fall and repeats it until the aims read complete', function()
            local run = newRun(allyData(), { 1 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.kill(1)
            run.update(1)
            assert(#run.guildleve.credits == 1)
            assert(run.guildleve.credits[1].index == 3 and run.guildleve.credits[1].value == 1)
            run.update(3)
            assert(#run.guildleve.credits == 1)
            -- An unsaved credit is sent again after the retry delay.
            run.update(6)
            assert(#run.guildleve.credits == 2)
            run.guildleve.aimsComplete = true
            run.update(12)
            assert(#run.guildleve.credits == 2)
            run.kill(4)
            run.update(13)
            assert(run.guildleve.abandoned == 0)
        end)

        it('publishes the row 4 ally HP percent only when it changes', function()
            local run = newRun(allyData(), { 1 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            assert(#run.guildleve.work == 0)
            run.world.mobs[4].hp = 40
            run.update(1)
            run.update(2)
            run.world.mobs[4].hp = 100
            run.update(3)
            local work = run.guildleve.work
            assert(#work == 2)
            assert(work[1][1] == 5 and work[1][2] == 40)
            assert(work[2][1] == 5 and work[2][2] == 100)
        end)

        it('fails when the ally falls before the first update', function()
            local run = newRun(allyData(), { 1 }, { 11, 12, 13 })
            run.create()
            run.kill(4)
            run.update(0)
            assert(run.guildleve.abandoned == 1)
        end)

        it('still fails when the ally falls after its credit but before the aims are done', function()
            local run = newRun(allyData(), { 1 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.kill(1)
            run.update(1)
            run.kill(4)
            run.update(2)
            assert(run.guildleve.abandoned == 1)
        end)

        it('credits an aim of several allies only while all of them stand', function()
            local data =
            {
                allies =
                {
                    { battleNpcId = 4, failOnDeath = false, aim = 4, creditAfter = { 1 } },
                    { battleNpcId = 5, failOnDeath = false, aim = 4, creditAfter = { 1 } },
                },
            }
            local run = newRun(data, { 1 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.kill(5)
            run.kill(1)
            run.update(1)
            assert(#run.guildleve.credits == 0 and run.guildleve.abandoned == 0)
        end)

        -- 1117: the leve fails when the escorted ally falls.
        it('fails the leve when the ally falls first', function()
            local run = newRun(allyData(), { 1 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            run.kill(4)
            run.update(1)
            assert(run.guildleve.abandoned == 1)
            assert(run.world.signals[#run.world.signals] == 'guildleveTimeout')
            assert(#run.guildleve.credits == 0)
        end)
    end)

    describe('reveal pairs', function()
        local function revealData(realPairs)
            return
            {
                reveal =
                {
                    realPairs = realPairs,
                    pairs =
                    {
                        { decoys = { 21, 22 }, revealed = { 1, 2 } },
                        { decoys = { 23, 24 }, revealed = { 3, 4 } },
                        { decoys = { 25, 26 }, revealed = { 5, 6 } },
                    },
                },
            }
        end

        local function started(realPairs)
            -- The last candidate is always drawn, so pair 1 stays real for one real pair.
            math.random = function(limit) return limit end
            local run = newRun(revealData(realPairs), { 21, 22, 23, 24, 25, 26 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            return run
        end

        it('spawns every decoy and no revealed form at the start', function()
            local run = started(1)
            for _, id in ipairs({ 21, 22, 23, 24, 25, 26 }) do
                assert(run.world.mobs[id] ~= nil)
            end

            assert(run.world.mobs[1] == nil and run.world.mobs[3] == nil and run.world.mobs[5] == nil)
        end)

        it('replaces a hit decoy pair of a real pair with its revealed enemies', function()
            local run = started(1)
            run.world.mobs[21].hp = 90
            run.update(1)
            assert(run.world.mobs[1] ~= nil and run.world.mobs[2] ~= nil)
            -- Revealed mobs are engaged once an update lists them live.
            assert(run.world.mobs[1].engaged == 0)
            run.update(2)
            assert(run.world.mobs[1].engaged == 1 and run.world.mobs[2].engaged == 1)
            run.update(3)
            assert(run.world.mobs[1].engaged == 1)
            assert(count(run.world.despawned, 21) == 1 and count(run.world.despawned, 22) == 1)
            assert(count(run.world.messages, TRUE_FORM) == 1)
            run.update(4)
            assert(count(run.world.messages, TRUE_FORM) == 1)
        end)

        it('despawns the living decoys when the leve completes and keeps the area', function()
            local run = started(1)
            run.world.mobs[21].hp = 90
            run.update(1)
            run.world.mobs[1].alive = false
            run.world.mobs[2].alive = false
            run.guildleve.aimsComplete = true
            run.guildleve.endGuildleve = function(self) self.isCompleted = true end
            run.area.contentFinished = function() error('the reward area stays open') end
            run.update(2)
            for _, id in ipairs({ 23, 24, 25, 26 }) do
                assert(count(run.world.despawned, id) == 1)
            end

            run.update(3)
            assert(count(run.world.despawned, 23) == 1)
        end)

        it('reveals a real pair whose decoy died between ticks', function()
            local run = started(1)
            run.kill(22)
            run.update(1)
            assert(run.world.mobs[1] ~= nil and run.world.mobs[2] ~= nil)
        end)

        it('shows nothing when a decoy of an unreal pair is hit', function()
            local run = started(1)
            run.world.mobs[25].hp = 10
            run.update(1)
            assert(run.world.mobs[5] == nil and #run.world.messages == 0)
        end)

        it('draws exactly the real pair count without repeats', function()
            math.random = function() return 1 end
            local run = newRun(revealData(2), { 21, 22, 23, 24, 25, 26 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            for _, id in ipairs({ 21, 23, 25 }) do
                run.world.mobs[id].hp = 1
            end

            run.update(1)
            local revealed = 0
            for _, id in ipairs({ 1, 3, 5 }) do
                if run.world.mobs[id] ~= nil then
                    revealed = revealed + 1
                end
            end

            assert(revealed == 2)
        end)
    end)

    local POINT_REQUIRES = 50072
    local SEARCH_FAILS = 50051
    local CREATURE_APPEARS = 50047
    local ARRIVED = 50067
    local LEFT = 50068

    local function pointRule(fields)
        local rule =
        {
            x = 0,
            y = 0,
            z = 0,
            trigger = 'examine',
            radius = 0,
            chance = 100,
            ids = {},
            trapIds = {},
            needsSupply = false,
            protect = false,
        }
        for key, value in pairs(fields) do
            rule[key] = value
        end

        return rule
    end

    local function heldRule(fields)
        local rule =
        {
            ids = {},
            repeatIds = {},
            countIds = {},
            on = 'aims',
            watch = 0,
            hpAtMost = 0,
            aim = 1,
            atLeast = 0,
            cooldown = 0,
            onDeath = false,
            holdCompletion = false,
            point = 1,
        }
        for key, value in pairs(fields) do
            rule[key] = value
        end

        return rule
    end

    -- Examines the newest shown actor of a point, the way its populace event does.
    local function examine(run, actor)
        assert(bahamut.guildleve.handlePointEvent(run.player, { actorId = actor.actorId }))
    end

    describe('points', function()
        it('credits a passed search and spawns its trap on a miss, then shows the point again', function()
            local data =
            {
                aim1 = 2,
                points =
                {
                    pointRule({ credit = 1, chance = 50, trapIds = { 31 } }),
                    pointRule({ credit = 1, chance = 50, trapIds = { 32 } }),
                },
            }
            local run = newRun(data, {}, { 11, 12, 13 })
            run.create()
            run.update(0)
            assert(#run.world.points == 2 and run.world.points[1].classId == 1200036)
            assert(not bahamut.guildleve.handlePointEvent(run.player, { actorId = 1 }))
            math.random = function() return 100 end
            examine(run, run.world.points[1])
            run.update(1)
            assert(run.world.mobs[31] ~= nil and #run.guildleve.credits == 0)
            assert(count(run.world.messages, SEARCH_FAILS) == 1 and count(run.world.messages, CREATURE_APPEARS) == 1)
            assert(run.world.operands[CREATURE_APPEARS] == 1, 'the line carries the creature count')
            assert(#run.world.toasts == 1 and run.world.toasts[1][1] == CREATURE_APPEARS and
                run.world.toasts[1][2] == 1)
            run.update(2)
            assert(#run.world.points == 2)
            run.kill(31)
            run.update(3)
            assert(#run.world.points == 3)
            math.random = function() return 1 end
            examine(run, run.world.points[3])
            examine(run, run.world.points[2])
            run.update(4)
            assert(#run.guildleve.credits == 2 and run.guildleve.credits[2].index == 0 and run.guildleve.credits[2].value == 2)
            assert(run.world.mobs[32] == nil)
        end)

        it('opens a following point only after the one it follows passed and its spawns fell', function()
            local data =
            {
                aim1 = 1,
                points = { pointRule({ ids = { 41 } }), pointRule({ credit = 1, after = 1 }) },
                adds = { heldRule({ ids = { 42 }, on = 'point', point = 1 }) },
            }
            local run = newRun(data, {}, { 11, 12, 13 })
            run.create()
            run.update(0)
            assert(#run.world.points == 1)
            examine(run, run.world.points[1])
            run.update(1)
            assert(run.world.mobs[41] ~= nil and count(run.world.messages, ENEMY_APPEARS) == 1)
            run.update(2)
            assert(#run.world.points == 1 and run.world.mobs[42] == nil)
            run.kill(41)
            run.update(3)
            -- The point rule calls its add as the next point opens.
            assert(#run.world.points == 2 and run.world.mobs[42] ~= nil)
            examine(run, run.world.points[2])
            run.update(4)
            assert(#run.guildleve.credits == 1 and run.guildleve.credits[1].value == 1)
        end)

        it('searches a bait point only while a supply charge is held and keeps the charge', function()
            local data =
            {
                aim1 = 1,
                supply = { ids = { 51 }, maximum = 1 },
                points = { pointRule({ credit = 1, needsSupply = true }) },
            }
            local run = newRun(data, {}, { 11, 12, 13 })
            run.create()
            assert(run.world.mobs[51] ~= nil)
            run.update(0)
            local work = run.guildleve.work
            assert(#work == 1 and work[1][1] == 4 and work[1][2] == 0)
            examine(run, run.world.points[1])
            run.update(1)
            assert(count(run.world.messages, POINT_REQUIRES) == 1 and #run.guildleve.credits == 0)
            run.kill(51)
            run.update(2)
            -- The fallen supply returns for the next charge.
            assert(run.world.mobs[51].alive and count(run.world.despawned, 51) == 1)
            assert(#work == 2 and work[2][1] == 4 and work[2][2] == 1)
            run.player.isAway = true
            run.update(3)
            assert(#work == 2)
            run.player.isAway = false
            run.update(4)
            run.update(5)
            assert(#work == 3 and work[3][1] == 4 and work[3][2] == 1)
            examine(run, run.world.points[1])
            run.update(6)
            assert(#run.guildleve.credits == 1 and #work == 3)
        end)

        it('counts the passed locations of a round and sends them again to a returning owner', function()
            local data =
            {
                directorClassPath = '/Director/Guildleve/PrivateGLBattleRoundNormal',
                points = { pointRule({}), pointRule({}) },
            }
            local run = newRun(data, {}, { 11, 12, 13 })
            run.create()
            run.update(0)
            local work = run.guildleve.work
            assert(#work == 1 and work[1][1] == 3 and work[1][2] == 0 and work[1][3] == 2)
            examine(run, run.world.points[1])
            run.update(1)
            run.update(2)
            assert(#work == 2 and work[2][2] == 1 and work[2][3] == 2)
            run.player.isAway = true
            run.update(3)
            run.player.isAway = false
            run.update(4)
            assert(#work == 3 and work[3][2] == 1)
        end)

        it('locks a protected find until the health rule watching it calls its reinforcements', function()
            local data =
            {
                points = { pointRule({ ids = { 61 }, protect = true }) },
                adds = { heldRule({ ids = { 62 }, on = 'health', watch = 61, hpAtMost = 99 }) },
            }
            local run = newRun(data, {}, { 11, 12, 13 })
            run.create()
            run.update(0)
            examine(run, run.world.points[1])
            run.update(1)
            -- The lock reaches the spawn before it is listed live, so no first hit can kill it.
            local guard = run.world.mobs[61]
            assert(guard.mods[bahamut.modifier.MINIMUM_HP_LOCK] == 1)
            run.update(2)
            assert(guard.mods[bahamut.modifier.MINIMUM_HP_LOCK] == 1 and run.world.mobs[62] == nil)
            guard.hp = 99
            run.update(3)
            assert(run.world.mobs[62] ~= nil and guard.mods[bahamut.modifier.MINIMUM_HP_LOCK] == 0)
            run.update(4)
            assert(guard.mods[bahamut.modifier.MINIMUM_HP_LOCK] == 0)
        end)

        it('waits for every staged fight before a crediting find opens', function()
            local data = { aim1 = 1, stages = { { 1 }, { 2 } }, points = { pointRule({ credit = 1 }) } }
            local run = newRun(data, { 1 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            assert(#run.world.points == 0)
            run.kill(1)
            run.update(1)
            assert(run.world.mobs[2] ~= nil and #run.world.points == 0)
            run.kill(2)
            run.update(2)
            assert(#run.world.points == 1)
        end)

        it('sends a point credit again while the leve stays open', function()
            local data = { aim1 = 1, aim2 = 1, points = { pointRule({ credit = 1 }) } }
            local run = newRun(data, { 1 }, { 11, 12, 13 })
            run.create()
            run.update(0)
            examine(run, run.world.points[1])
            run.update(1)
            run.update(5)
            assert(#run.guildleve.credits == 1)
            run.update(6)
            assert(#run.guildleve.credits == 2 and run.guildleve.credits[2].index == 0 and run.guildleve.credits[2].value == 1)
            run.guildleve.aimsComplete = true
            run.update(20)
            assert(#run.guildleve.credits == 2)
        end)

        it('calls the summon held on a point aim once its finds are credited', function()
            local data =
            {
                aim1 = 1,
                points = { pointRule({ credit = 1 }) },
                adds = { heldRule({ ids = { 71 }, on = 'aim', aim = 1, holdCompletion = true }) },
            }
            local run = newRun(data, {}, { 11, 12, 13 })
            run.create()
            run.update(0)
            assert(run.world.mobs[71] == nil)
            examine(run, run.world.points[1])
            run.update(1)
            assert(run.world.mobs[71] ~= nil)
        end)

        it('credits an item row once when a released group has fallen', function()
            local data =
            {
                aim1 = 1,
                aim4 = 1,
                points = { pointRule({ credit = 1 }) },
                adds = { heldRule({ ids = { 71 }, on = 'aim', aim = 1, holdCompletion = true, creditAim = 4 }) },
            }
            local run = newRun(data, {}, { 11, 12, 13 })
            run.create()
            run.update(0)
            examine(run, run.world.points[1])
            run.update(1)
            run.update(2)
            assert(run.world.mobs[71] ~= nil and #run.guildleve.credits == 1)
            run.kill(71)
            run.update(3)
            assert(#run.guildleve.credits == 2 and run.guildleve.credits[2].index == 3 and run.guildleve.credits[2].value == 1)
            -- Sent again until the aims read complete, and never counted twice.
            run.update(20)
            assert(run.guildleve.credits[#run.guildleve.credits].value == 1)
            assert(#run.guildleve.credits > 2)
        end)
    end)

    describe('content command', function()
        local function detectData()
            return
            {
                aim1 = 2,
                reveal = { realPairs = 1, pairs = { { decoys = { 21 }, revealed = { 1 } }, { decoys = { 22 }, revealed = { 2 } } } },
                supply = { ids = { 51 }, maximum = 2, command = 40002 },
            }
        end

        it('offers the command while a charge is held and spends one per use on a decoy', function()
            -- The last candidate is always drawn, so pair 1 is the real pair.
            math.random = function(limit) return limit end
            local run = newRun(detectData(), { 21, 22 }, { 11, 12, 13 })
            -- A respawned supply actor keeps its native actor id.
            local supplyActorId
            local worldManager = _G.getWorldManager
            _G.getWorldManager = function()
                local manager = worldManager()
                local spawn = manager.spawnBattleNpcById
                manager.spawnBattleNpcById = function(self, id, area)
                    local mob = spawn(self, id, area)
                    if id == 51 then
                        supplyActorId = supplyActorId or mob.actorId
                        mob.actorId = supplyActorId
                    end

                    return mob
                end
                return manager
            end
            run.create()
            run.update(0)
            assert(not bahamut.guildleve.handleContentCommand({ actorId = 999 }, run.world.mobs[21].actorId))
            assert(bahamut.guildleve.handleContentCommand(run.player, run.world.mobs[21].actorId))
            run.update(1)
            assert(run.world.mobs[1] == nil and #run.guildleve.work == 0)
            run.kill(51)
            run.update(2)
            assert(#run.guildleve.work == 2)
            assert(run.guildleve.work[1][1] == 0 and run.guildleve.work[1][2] == 40002)
            assert(run.guildleve.work[2][1] == 1 and run.guildleve.work[2][2] == 1)
            -- A false pair turns on the user and the spent charge withdraws the command.
            bahamut.guildleve.handleContentCommand(run.player, run.world.mobs[22].actorId)
            run.update(3)
            assert(run.world.mobs[22].engaged == 1 and run.world.mobs[2] == nil)
            assert(run.guildleve.work[3][1] == 0 and run.guildleve.work[3][2] == 0)
            assert(run.guildleve.work[4][1] == 1 and run.guildleve.work[4][2] == 0)
            run.kill(51)
            run.update(4)
            bahamut.guildleve.handleContentCommand(run.player, run.world.mobs[21].actorId)
            run.update(5)
            run.update(6)
            assert(run.world.mobs[1] ~= nil and count(run.world.messages, TRUE_FORM) == 1)
        end)
    end)

    describe('defense', function()
        before_each(function()
            if bahamut.utils == nil or bahamut.utils.hasLivePosition == nil then
                dofile('scripts/utils/utils.lua')
            end
        end)

        it('runs its clock only inside the radius, calls its waves and ends with the final attack', function()
            math.random = function() return 1 end
            local data =
            {
                survive =
                {
                    seconds = 3,
                    radius = 30,
                    x = 0,
                    y = 0,
                    z = 0,
                    waves = { { at = 0, choices = { { 81 }, { 82 } } }, { at = 2, choices = { { 83 } } } },
                    final = { 1 },
                },
            }
            local run = newRun(data, {}, { 11, 12, 13 })
            run.player.positionX, run.player.positionY, run.player.positionZ = 100, 1, 0
            run.create()
            run.update(0)
            -- The row reads the full time, stopped, before the owner arrives.
            assert(run.world.mobs[81] == nil and #run.guildleve.work == 1)
            assert(run.guildleve.work[1][1] == 2 and run.guildleve.work[1][2] == 3 and run.guildleve.work[1][3] == 1)
            run.player.positionX = 0
            run.update(1)
            assert(run.world.mobs[81] ~= nil and run.world.mobs[82] == nil and count(run.world.messages, ARRIVED) == 1)
            assert(run.guildleve.work[2][1] == 2 and run.guildleve.work[2][2] == 2 and run.guildleve.work[2][3] == 0)
            run.player.positionX = 100
            run.update(5)
            assert(count(run.world.messages, LEFT) == 1 and run.world.mobs[83] == nil)
            assert(run.guildleve.work[3][2] == 2 and run.guildleve.work[3][3] == 1)
            run.player.positionX = 0
            run.update(6)
            assert(run.world.mobs[83] ~= nil and run.world.mobs[1] == nil)
            run.update(7)
            local last = run.guildleve.work[#run.guildleve.work]
            assert(run.world.mobs[1] ~= nil and last[2] == 0 and last[3] == 0)
            assert(count(run.world.messages, ENEMY_APPEARS) == 3)
        end)

        it('holds a defense without aims open until its clock runs out', function()
            math.random = function() return 1 end
            local data =
            {
                survive =
                {
                    seconds = 2,
                    radius = 30,
                    x = 0,
                    y = 0,
                    z = 0,
                    waves = { { at = 0, choices = { { 81 } } } },
                    final = {},
                },
            }
            local run = newRun(data, {}, { 11, 12, 13 })
            run.player.positionX, run.player.positionY, run.player.positionZ = 0, 1, 0
            run.guildleve.aimsComplete = true
            local ends = 0
            run.guildleve.endGuildleve = function(self)
                ends = ends + 1
                self.isCompleted = true
            end
            run.create()
            run.update(0)
            assert(run.world.mobs[81] ~= nil)
            -- An away owner keeps its last position but stops the clock.
            run.player.isAway = true
            local sent = #run.guildleve.work
            run.update(1)
            run.update(2)
            assert(count(run.world.messages, LEFT) == 1 and #run.guildleve.work == sent + 1)
            assert(run.guildleve.work[sent + 1][2] == 2 and run.guildleve.work[sent + 1][3] == 1)
            -- The returning client is sent the clock again.
            run.player.isAway = false
            run.update(3)
            assert(ends == 0 and #run.world.signals == 0 and #run.guildleve.work == sent + 2)
            assert(run.guildleve.work[sent + 2][2] == 1 and run.guildleve.work[sent + 2][3] == 0)
            run.update(4)
            run.update(5)
            assert(ends == 1 and run.world.signals[1] == 'battleComplete')
            assert(count(run.world.messages, ENEMY_APPEARS) == 1)
        end)
    end)

    it('clears its run state when the attempt is abandoned', function()
        local run = newRun({ stages = { { 1 }, { 2 } } }, { 1 }, { 11, 12, 13 })
        run.create()
        local runId = run.area.runId
        assert(bahamut.content.runs[runId] ~= nil)
        run.area.contentFinished = function() end
        run.director.endDirector = function() end
        run.guildleve.endDirector = function() end
        run.content.onAbort(run.player, run.area, run.director)
        assert(bahamut.content.runs[runId] == nil and run.guildleve.abandoned == 1)
    end)
end)
