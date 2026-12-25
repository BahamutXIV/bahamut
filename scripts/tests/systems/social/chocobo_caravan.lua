-----------------------------------
-- Spec: Chocobo caravan lifecycle
-----------------------------------

describe('chocobo caravan lifecycle', function()
    local previousWorldManager
    local previousClientFunction
    local content
    local player
    local area
    local director
    local escort
    local enemies
    local nextActorId
    local nextRunId = 0
    local completionCalls
    local failures
    local steps
    local finished
    local publicWarps
    local leader
    local members

    setup(function()
        previousWorldManager = _G.getWorldManager
        previousClientFunction = _G.callClientFunction
    end)

    teardown(function()
        _G.getWorldManager = previousWorldManager
        _G.callClientFunction = previousClientFunction
    end)

    before_each(function()
        dofile('scripts/data/caravan_routes.lua')
        require('globals/caravan')
        content = dofile('scripts/caravans/Regional.lua')
        enemies = {}
        nextActorId = 0x1000
        completionCalls = 0
        failures = {}
        steps = {}
        finished = 0
        publicWarps = 0
        leader = nil
        members = {}
        local private = { name = bahamut.caravan.areaName }
        player =
        {
            actorId = 0x100,
            gcCurrent = 1,
            pendingCaravanCargo = 0,
            pendingCaravanSeals = 0,
            pendingCaravanGreens = 0,
            pendingCaravanRunCargo = 0,
            endEvent = function() end,
            dead = false,
            groupId = 0,
            getZoneId = function() return 130 end,
            getServerTime = function() return 1000 end,
            getPrivateArea = function() return private end,
            getContentGroupId = function(self) return self.groupId end,
            isDead = function(self) return self.dead end,
            getHP = function(self) return self.dead and 0 or 1000 end,
            getPartyEntrants = function() return {} end,
        }
        nextRunId = nextRunId + 1
        director =
        {
            actorId = 0x800,
            runId = nextRunId,
            addMember = function() end,
            startContentGroup = function() end,
            updateCaravan = function(self, finishTime, progress, movement, hpStatus)
                self.progress = progress
                self.movement = movement
                self.hpStatus = hpStatus
            end,
            setCaravanStep = function(_, step)
                assert(finished == 0, 'a step must precede the area close')
                steps[#steps + 1] = step
            end,
            failCaravan = function(_, greens)
                assert(finished == 0, 'greens must precede the area close')
                failures[#failures + 1] = greens
            end,
            completeCaravan = function(self, cargo, company, offset, seals)
                completionCalls = completionCalls + 1
                player.pendingCaravanSeals = seals
                player.pendingCaravanRunCargo = cargo
                player.pendingCaravanCargo = cargo
                player.pendingCaravanCompany = company
                player.pendingCaravanOffset = offset
                player.pendingCaravanKills = 4
            end,
        }
        local function newActor()
            nextActorId = nextActorId + 1
            return
            {
                actorId = nextActorId,
                hp = 3000,
                getHP = function(self) return self.hp end,
                getMaxHP = function() return 3000 end,
                moveTo = function(self, x, y, z) self.x, self.y, self.z = x, y, z end,
                addBaseEnmity = function() end,
                engage = function() end,
            }
        end
        area =
        {
            runId = nextRunId,
            runElapsedSeconds = 0,
            warpComplete = true,
            getAllies = function() return escort and escort.hp > 0 and { escort } or {} end,
            getMobs = function() return enemies end,
            getContentDirector = function() return director end,
            spawnActor = function(_, classId, uniqueId, x, y, z)
                if uniqueId == 'Caravan_Leader' then
                    leader = { classId = classId, x = x, y = y, z = z }
                end

                return newActor()
            end,
            getPlayers = function() return members end,
            contentFinished = function()
                finished = finished + 1
                content.onDestroy(player, area, director)
            end,
        }
        _G.getWorldManager = function()
            return
            {
                spawnBattleNpcById = function(id)
                    local actor = newActor()
                    if id == 130900 then
                        escort = actor
                    else
                        enemies[#enemies + 1] = actor
                    end

                    return actor
                end,
                warpToPublicArea = function()
                    publicWarps = publicWarps + 1
                    private = nil
                end,
            }
        end
        content.onCreate(player, area, director)
    end)

    local function tick(seconds)
        area.runElapsedSeconds = seconds
        content.onUpdate(player, area, director)
    end

    local function sentSteps()
        return table.concat(steps, ',')
    end

    local function succeed()
        tick(8)
        enemies = {}
        tick(8)
        tick(16)
        enemies = {}
        tick(16)
        tick(24)
    end

    it('starts and progresses without depending on tick count', function()
        assert(content:runOf(area) ~= nil)
        assert(bahamut.caravan.getDirectorRun(director) == content:runOf(area))
        tick(4)
        assert(director.progress == 16)
        assert(escort.x > 1121.300)
        tick(4)
        assert(director.progress == 16)
    end)

    it('holds at each wave and queues success once', function()
        tick(8)
        assert(#enemies == 2 and director.movement == 2)
        tick(10)
        assert(director.progress == 33)
        enemies = {}
        tick(10)
        tick(18)
        assert(#enemies == 2)
        enemies = {}
        tick(18)
        tick(26)
        assert(completionCalls == 1 and finished == 0 and publicWarps == 0)
        tick(27)
        assert(completionCalls == 1 and finished == 0)
        assert(sentSteps() == '40,70,80')
        assert(player.pendingCaravanCargo == 9)
    end)

    it('pays seals by the packs delivered', function()
        local low = bahamut.caravan.routes[1500213]
        local high = bahamut.caravan.routes[1500284]
        local packs = { 0, 2, 3, 5, 6, 8, 9 }
        local lowSeals = { 15, 15, 25, 25, 35, 35, 50 }
        local highSeals = { 50, 50, 75, 75, 100, 100, 150 }
        for index, cargo in ipairs(packs) do
            assert(bahamut.caravan.sealsFor(low, cargo) == lowSeals[index])
            assert(bahamut.caravan.sealsFor(high, cargo) == highSeals[index])
        end

        assert(not pcall(bahamut.caravan.sealsFor, low, 10))
    end)

    it('gives each route its level of rewards', function()
        for classId, greens in pairs({ [1500213] = 8, [1500214] = 8, [1500215] = 8, [1500284] = 12 }) do
            local reward = bahamut.caravan.routes[classId].reward
            assert(reward.greens == greens)
            assert(reward.seals[4] == (greens == 8 and 50 or 150))
        end
    end)

    local function useGuide(answer)
        local guide = dofile('scripts/actor_templates/populace/PopulaceCaravanGuide.lua')
        local dialogues = 0
        _G.callClientFunction = function(_, name, cargo, seals, company, playerCompany, kills, offset)
            assert(name == 'caravanGuardReward')
            assert(cargo == 9 and seals == nil and company == 1 and playerCompany == 1 and kills == 4 and offset == 0)
            dialogues = dialogues + 1
            return answer
        end
        guide.onEventStarted(player, {}, 'talkDefault')
        assert(dialogues == 1)
    end

    it('pays the claim once and returns the player only on yes', function()
        succeed()
        assert(leader.classId == 1500290)
        assert(math.abs(leader.x - (1121.300 + math.sin(1.100) * 120)) < 0.001)
        local claims = 0
        player.claimCaravanReward = function(self, greensOnly)
            assert(greensOnly == nil)
            claims = claims + 1
            self.pendingCaravanCargo = 0
            self.pendingCaravanSeals = 0
        end
        useGuide(2)
        assert(claims == 1 and publicWarps == 0)
        useGuide(2)
        assert(claims == 1 and publicWarps == 0)
        useGuide(1)
        assert(claims == 1 and publicWarps == 1)
        tick(25)
        assert(finished == 1 and publicWarps == 1)
    end)

    it('reads the latest run\'s packs for the reward line', function()
        succeed()
        player.pendingCaravanCargo = 18
        player.pendingCaravanSeals = 100
        player.claimCaravanReward = function() end
        useGuide(2)
    end)

    it('claims lone greens without playing an empty reward line', function()
        local guide = dofile('scripts/actor_templates/populace/PopulaceCaravanGuide.lua')
        player.getPrivateArea = function() return nil end
        player.pendingCaravanGreens = 8
        local claimed
        player.claimCaravanReward = function(self, greensOnly)
            claimed = greensOnly
            self.pendingCaravanGreens = 0
        end
        local calls = {}
        _G.callClientFunction = function(_, name)
            calls[#calls + 1] = name
        end
        guide.onEventStarted(player, {}, 'talkDefault')
        assert(claimed == true)
        assert(table.concat(calls, ',') == 'caravanGuardOffer')
    end)

    it('lets any company collect greens at the issuing manager', function()
        local manager = dofile('scripts/actor_templates/populace/PopulaceCaravanManager.lua')
        player.getPrivateArea = function() return nil end
        player.gcCurrent = 2
        player.pendingCaravanGreens = 8
        local claimed
        player.claimCaravanReward = function(_, greensOnly) claimed = greensOnly end
        _G.callClientFunction = function(_, name)
            assert(name == 'caravanGuardOther')
        end
        manager.onEventStarted(player, { actorClassId = 1500213 }, 'talkDefault')
        assert(claimed == true)
    end)

    it('closes a successful run when the clock runs out', function()
        succeed()
        tick(299)
        assert(finished == 0 and publicWarps == 0)
        tick(300)
        assert(finished == 1 and publicWarps == 1 and completionCalls == 1)
        assert(sentSteps() == '40,70,80')
    end)

    it('does not fail a successful run on owner KO', function()
        succeed()
        player.dead = true
        tick(25)
        assert(finished == 0 and sentSteps() == '40,70,80')
    end)

    it('waits for the members still in the area after the owner leaves', function()
        succeed()
        members = { player, { actorId = 0x200 } }
        player.getPrivateArea = function() return nil end
        tick(25)
        assert(finished == 0)
        members = { player }
        tick(26)
        assert(finished == 1 and publicWarps == 0)
    end)

    it('offers no abandon at the manager after success', function()
        succeed()
        local manager = dofile('scripts/actor_templates/populace/PopulaceCaravanManager.lua')
        player.getDirector = function() return director end
        _G.callClientFunction = function() error('no dialogue expected') end
        manager.onEventStarted(player, { actorClassId = 1500213 }, 'talkDefault')
        assert(finished == 0)
    end)

    it('admits signup with pending cargo and forwards the route initializer', function()
        succeed()
        _G.getWorldManager().warpToPublicArea()
        local created = false
        local warped = false
        player.getZone = function()
            return
            {
                createContentArea = function(
                    self,
                    owner,
                    path,
                    contentScript,
                    name,
                    directorPath,
                    zoneId,
                    company,
                    placeStart,
                    placeEnd,
                    name1,
                    name2,
                    name3)
                    assert(owner == player and name == bahamut.caravan.areaName)
                    assert(contentScript == 'CaravanGuard/CaravanGuardDirector' and directorPath == contentScript)
                    assert(zoneId == 130 and company == 1 and placeStart == 1031 and placeEnd == 1030)
                    assert(name1 == 3210501 and name2 == 3210502 and name3 == 3210503)
                    created = true
                    return area
                end,
            }
        end
        player.addDirector = function(self, added) assert(added == director) end
        director.startDirector = function(self, immediate) assert(immediate) end
        _G.getWorldManager = function()
            return
            {
                changeZoneContent = function(_self, _player, _area, _x, _y, _z, _rot, spawnType)
                    assert(spawnType == 15, 'no script releases a type 16 loading screen')
                    warped = true
                end,
            }
        end
        assert(bahamut.caravan.start(player, { actorClassId = 1500213 }) == true)
        assert(created and warped)
        assert(player.pendingCaravanCargo == 9)
    end)

    it('fails when the caravan is destroyed before arrival', function()
        tick(1)
        escort.hp = 0
        tick(24)
        assert(sentSteps() == '40,70,90')
        assert(finished == 1 and completionCalls == 0)
        assert(table.concat(failures, ',') == '8')
        assert(player.pendingCaravanCargo == 0)
        assert(content:runOf(area) == nil)
    end)

    it('times out even before the client arrives', function()
        area.warpComplete = false
        tick(299)
        assert(finished == 0 and sentSteps() == '')
        tick(300)
        assert(finished == 1 and completionCalls == 0 and #failures == 0)
        assert(player.pendingCaravanCargo == 0)
    end)

    it('abandons without a reward and ignores repeated aborts', function()
        tick(1)
        content.onAbort(player, area, director)
        content.onAbort(player, area, director)
        assert(sentSteps() == '40,70')
        assert(finished == 1 and completionCalls == 0 and #failures == 0)
        assert(player.pendingCaravanCargo == 0)
    end)

    it('releases script state on disconnect destruction', function()
        content.onDestroy(player, area, director)
        tick(10)
        assert(content:runOf(area) == nil)
        assert(finished == 0 and completionCalls == 0)
    end)

    it('refuses a second concurrent run', function()
        player.groupId = 1
        assert(bahamut.caravan.start(player, { actorClassId = 1500213 }) == false)
        assert(content:runOf(area) ~= nil)
    end)

    it('fails on owner KO', function()
        tick(0)
        player.dead = true
        tick(1)
        assert(finished == 1 and completionCalls == 0)
        assert(sentSteps() == '40,70,90')
    end)

    it('sends no closing step when the owner has left the area', function()
        tick(0)
        player.getPrivateArea = function() return nil end
        tick(1)
        assert(finished == 1 and publicWarps == 0 and #failures == 0)
        assert(sentSteps() == '40,70')
    end)

    it('keeps another run when a different area is destroyed', function()
        local otherArea = { runId = nextRunId + 1000 }
        local otherState = { ownerId = 0x200 }
        content:begin(otherArea, otherState)
        content.onDestroy(player, area, director)
        assert(content:runOf(otherArea) == otherState)
        content.onDestroy(player, otherArea, director)
        assert(content:runOf(otherArea) == nil)
    end)

    local function prepareStart(zoneId, now)
        local starter = setmetatable(
            {
                getZoneId = function() return zoneId end,
                getServerTime = function() return now end,
                getPrivateArea = function() return nil end,
                addDirector = function() end,
                getZone = function()
                    return { createContentArea = function() return area end }
                end,
            }, { __index = player })
        director.startDirector = function() end
        _G.getWorldManager = function()
            return
            {
                spawnBattleNpcById = function() return { actorId = 0x2000, hp = 1 } end,
                changeZoneContent = function() end,
            }
        end

        return starter
    end

    local function createRun(zoneId, now)
        local created = setmetatable({ runId = nextRunId + 5000 }, { __index = area })
        content.onCreate(prepareStart(zoneId, now), created, director)
    end

    it('starts a high route once per interval for every player', function()
        bahamut.caravan.startedAt = {}
        createRun(129, 5000)

        local early = prepareStart(129, 5899)
        assert(bahamut.caravan.start(early, { actorClassId = 1500284 }) == false)
        early.actorId = 0x200
        assert(bahamut.caravan.start(early, { actorClassId = 1500284 }) == false)
        assert(bahamut.caravan.start(prepareStart(129, 5900), { actorClassId = 1500284 }) == true)
    end)

    it('leaves low routes without a start interval', function()
        bahamut.caravan.startedAt = {}
        createRun(130, 5000)
        assert(bahamut.caravan.start(prepareStart(130, 5000), { actorClassId = 1500213 }) == true)
    end)

    it('keeps the interval free when the run is not created', function()
        bahamut.caravan.startedAt = {}
        assert(bahamut.caravan.start(prepareStart(129, 5000), { actorClassId = 1500284 }) == true)

        local broken = setmetatable(
            {
                runId = nextRunId + 6000,
                spawnActor = function() return nil end,
            }, { __index = area })
        assert(not pcall(content.onCreate, prepareStart(129, 5000), broken, director))
        assert(bahamut.caravan.startedAt[1500284] == nil)
    end)

    it('frees the interval when the area is destroyed before its first tick', function()
        bahamut.caravan.startedAt = {}
        local starter = prepareStart(129, 5000)
        local refused = setmetatable({ runId = nextRunId + 7000 }, { __index = area })
        content.onCreate(starter, refused, director)
        content.onDestroy(starter, refused, director)
        assert(bahamut.caravan.startedAt[1500284] == nil)
    end)
end)
