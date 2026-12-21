-----------------------------------
-- Spec: Content Duty Helpers
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/game_message.lua')

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

-- The shared duty helpers on Content and Instance, run against fakes that
-- record every message, close, warp, phase write and engage in one log.
describe('content duty helpers', function()
    local masterActorId = 7
    local gameMessage = bahamut.gameMessage

    -- A spawn id doubles as the spawned actor's id, so a spec reads either.
    local function newHarness()
        local h = { log = {}, messages = {}, refused = {}, engaged = {}, actors = {}, closed = 0 }
        local env = {}
        for _, name in ipairs({ 'pairs', 'type', 'math', 'error', 'setmetatable', 'rawget', 'rawset' }) do
            env[name] = _G[name]
        end

        env.bahamut =
        {
            messageType = bahamut.messageType,
            gameMessage = gameMessage,
            actorState = { ACTIVE = 'active' },
            ally =
            {
                engageTarget = function(mob, owner)
                    h.engaged[#h.engaged + 1] = { mob = mob, owner = owner }
                end,
            },
        }
        env.getWorldMaster = function() return { actorId = masterActorId } end

        local manager =
        {
            spawnBattleNpcById = function(spawnId)
                if h.refused[spawnId] then
                    return nil
                end

                return { actorId = spawnId, changeState = function(self, state) self.state = state end }
            end,
            warpToPublicArea = function(_, _player, x, y, z, rot)
                h.log[#h.log + 1] = 'warp ' .. table.concat({ x, y, z, rot }, ' ')
            end,
        }
        env.getWorldManager = function() return manager end

        local _, instance = bahamut.test.content.load(env)
        h.content = instance:new({ name = 'Spec_Duty', questActorId = 99, retryPhase = 3 })

        h.player =
        {
            privateName = nil,
            getPrivateArea = function(self)
                return self.privateName and { name = self.privateName } or nil
            end,
            getActorInInstance = function(_, actorId) return h.actors[actorId] end,
        }

        h.director = { addMember = function() end }

        h.area =
        {
            runId = 1,
            sendGameMessage = function(_, actorId, messageId, messageType, ...)
                h.messages[#h.messages + 1] =
                { actorId = actorId, id = messageId, messageType = messageType, args = { ... } }
                h.log[#h.log + 1] = 'message ' .. messageId
            end,
            contentFinished = function()
                h.closed = h.closed + 1
                h.log[#h.log + 1] = 'close'
            end,
            setQuestPhase = function(_, actorId, phase)
                h.log[#h.log + 1] = 'phase ' .. actorId .. ' ' .. phase
            end,
            getPlayers = function()
                local done = false
                return function()
                    if done then return nil end

                    done = true
                    return h.player
                end
            end,
        }

        h.run = h.content:begin(h.area, {})
        return h
    end

    local function messageIds(h)
        local ids = {}
        for i, message in ipairs(h.messages) do
            ids[i] = message.id
        end

        return ids
    end

    local function asString(list)
        return table.concat(list, ',')
    end

    describe('lines', function()
        it('sends entry lines in list order once, and a delayed line waits for its at', function()
            local h = newHarness()
            local lines =
            {
                { gameMessage.BOUND_BY_DUTY },
                { gameMessage.M51_DEFEAT_ENEMY_GROUP, 'Boss', 2 },
                { gameMessage.TIME_REMAINING,         30,     at = 60 },
            }

            h.content:sendEntryLines(h.run, h.area, 100, lines)
            h.content:sendEntryLines(h.run, h.area, 130, lines)
            assert(asString(messageIds(h)) == gameMessage.BOUND_BY_DUTY .. ',' .. gameMessage.M51_DEFEAT_ENEMY_GROUP,
                'the undelayed lines go out once in order, got ' .. asString(messageIds(h)))
            assert(h.messages[1].actorId == masterActorId, 'a line comes from the world master')
            assert(h.messages[1].messageType == bahamut.messageType.SYSTEM, 'a line is a system message')
            assert(h.messages[2].args[1] == 'Boss' and h.messages[2].args[2] == 2, 'a line carries its arguments')

            h.content:sendEntryLines(h.run, h.area, 159, lines)
            assert(#h.messages == 2, 'the delayed line waits for its at, counted from the first call')

            h.content:sendEntryLines(h.run, h.area, 160, lines)
            h.content:sendEntryLines(h.run, h.area, 400, lines)
            assert(#h.messages == 3 and h.messages[3].id == gameMessage.TIME_REMAINING
                and h.messages[3].args[1] == 30, 'the delayed line goes out once when due')
        end)

        it('sends the default reminders once each at 600, 1200 and 1500 seconds', function()
            local h = newHarness()
            local sentAt = {}
            for _, elapsed in ipairs({ 0, 599, 600, 650, 1199, 1200, 1499, 1500, 1800 }) do
                local before = #h.messages
                h.content:sendReminders(h.run, h.area, elapsed)
                if #h.messages > before then
                    sentAt[#sentAt + 1] = elapsed
                end
            end

            assert(asString(sentAt) == '600,1200,1500', 'reminders go out at 600, 1200, 1500, got ' .. asString(sentAt))
            assert(#h.messages == 3, 'each reminder goes out once')
            assert(h.messages[1].id == gameMessage.TIME_REMAINING and h.messages[1].args[1] == 20)
            assert(h.messages[2].args[1] == 10 and h.messages[3].args[1] == 5)
        end)
    end)

    describe('run close', function()
        it('does not close while the owner stands in this duty', function()
            local h = newHarness()
            h.player.privateName = 'Spec_Duty'

            assert(h.content:closeIfOwnerGone(h.player, h.area) == false)
            assert(h.closed == 0 and not h.run.done, 'a present owner leaves the run open')
        end)

        it('reports an owner in another private area without closing', function()
            local h = newHarness()
            h.player.privateName = 'Other_Duty'

            assert(h.content:closeIfOwnerGone(h.player, h.area) == true)
            assert(h.closed == 0 and not h.run.done, 'the owner finished elsewhere, so this area is left alone')
        end)

        it('closes the area once the owner stands in no private area', function()
            local h = newHarness()

            assert(h.content:closeIfOwnerGone(h.player, h.area) == true)
            assert(h.closed == 1 and h.run.done == true, 'the run is done and the area closed')
        end)

        local function failHarness(quest)
            local h = newHarness()
            h.content.publicEject = { x = 1, y = 2, z = 3, rot = 0.5 }
            h.run.quest = quest
            return h
        end

        local heldQuest = { isValid = function() return true end }

        it('fails a run in order: phase write, unbind line, close, warp', function()
            local h = failHarness(heldQuest)

            h.content:failRun(h.run, h.area, h.player, true)
            assert(asString(h.log) == 'phase 99 3,message ' .. gameMessage.UNBOUND_FROM_DUTY .. ',close,warp 1 2 3 0.5',
                'failure order, got ' .. asString(h.log))
            assert(h.run.done == true)
        end)

        it('skips the phase write when the run lost its quest', function()
            local h = failHarness({ isValid = function() return false end })

            h.content:failRun(h.run, h.area, h.player, true)
            assert(asString(h.log) == 'message ' .. gameMessage.UNBOUND_FROM_DUTY .. ',close,warp 1 2 3 0.5',
                'a lost quest is not rewritten, got ' .. asString(h.log))
        end)

        it('skips the warp when eject is false', function()
            local h = failHarness(heldQuest)

            h.content:failRun(h.run, h.area, h.player, false)
            assert(asString(h.log) == 'phase 99 3,message ' .. gameMessage.UNBOUND_FROM_DUTY .. ',close',
                'no warp without eject, got ' .. asString(h.log))
        end)
    end)

    describe('waves', function()
        local waves = { { 10, 11 }, { 20, 21 } }

        it('leaves the tracked wave as it was when a spawn is refused', function()
            local h = newHarness()
            local mobs = h.content:spawnWave(h.run, h.area, waves, 1, 5)
            assert(mobs ~= nil and #mobs == 2 and mobs[1].state == 'active', 'wave one spawns active')
            assert(h.run.wave == 1 and h.run.waveStartedAt == 5)
            assert(h.run.members[10].seen == false and h.run.members[11].engaged == false)
            local members = h.run.members

            h.refused[21] = true
            assert(h.content:spawnWave(h.run, h.area, waves, 2, 50) == nil, 'a refused spawn returns nil')
            assert(h.run.wave == 1 and h.run.waveStartedAt == 5, 'the wave counters stay')
            assert(h.run.members == members and members[10] ~= nil and members[20] == nil,
                'the tracked members stay')
        end)

        local function spawnedWave()
            local h = newHarness()
            local mobs = h.content:spawnWave(h.run, h.area, waves, 1, 0)
            return h, mobs
        end

        it('proves a wave defeated once a member was seen', function()
            local h, mobs = spawnedWave()
            local stranger = { actorId = 99 }

            local present = h.content:presentMembers(h.run, { mobs[1], stranger })
            assert(#present == 1 and present[1] == mobs[1], 'only tracked members are present')
            assert(h.run.members[10].seen and not h.run.members[11].seen)
            assert(h.content:waveDefeated(h.run, 1, 5) == true, 'a sighted wave that emptied was killed')
        end)

        it('does not call an unseen wave defeated inside the grace period', function()
            local h = spawnedWave()

            assert(h.content:waveDefeated(h.run, 4, 5) == false)
        end)

        it('calls an unseen wave defeated once the grace period passes', function()
            local h = spawnedWave()

            assert(h.content:waveDefeated(h.run, 5, 5) == true)
        end)

        it('engages each member once, after the delay', function()
            local h, mobs = spawnedWave()

            h.content:engageWave(h.run, h.area, mobs, 2, 3)
            assert(#h.engaged == 0, 'the wave waits for its delay')

            h.content:engageWave(h.run, h.area, mobs, 3, 3)
            h.content:engageWave(h.run, h.area, mobs, 4, 3)
            assert(#h.engaged == 2, 'each member is engaged once, got ' .. #h.engaged)
            assert(h.engaged[1].owner == h.player and h.engaged[2].owner == h.player, 'the owner is the target')
            assert(h.engaged[1].mob ~= h.engaged[2].mob)
        end)
    end)

    describe('targets', function()
        local function spawnedTargets()
            local h = newHarness()
            assert(h.content:spawnTargets(h.run, h.area, h.director, { 30, 31 }))
            return h
        end

        it('counts a target felled before its first tick', function()
            local h = spawnedTargets()
            h.actors[30] = { getHP = function() return 0 end }
            h.actors[31] = { getHP = function() return 0 end }

            assert(h.content:targetsRemain(h.run, h.player, {}) == false)
            assert(h.run.defeated[30] and h.run.defeated[31])
        end)

        it('refuses a removal that is not a zero HP kill', function()
            local h = spawnedTargets()
            h.actors[30] = { getHP = function() return 0 end }
            h.actors[31] = { getHP = function() return 12 end }

            assert(h.content:targetsRemain(h.run, h.player, {}) == true, 'a target with HP left remains')
            assert(h.run.defeated[30] and not h.run.defeated[31], 'only the zero HP target is defeated')

            h.actors[31] = nil
            assert(h.content:targetsRemain(h.run, h.player, {}) == true, 'an unresolved target remains')
        end)
    end)

    describe('keyed roster', function()
        it('fails a member that never reaches the roster inside the grace window', function()
            local h = newHarness()
            h.run.members = {}
            local arriving = h.content:spawnMember(h.run, h.area, h.director, 40, 'a', 10)
            h.content:spawnMember(h.run, h.area, h.director, 41, 'b', 10)

            local live, counts, byKey = h.content:readRoster(h.run, { arriving })
            assert(live[40] == arriving and live[41] == nil, 'only the listed member is live')
            assert(counts.a == 1 and counts.b == nil and byKey.a == arriving)

            assert(h.content:markArrivals(h.run, live, 12, 5) == true, 'inside the grace window')
            assert(h.run.members[40].seen and not h.run.members[41].seen)
            assert(h.content:anyPending(h.run) == true, 'the absent member is still pending')

            assert(h.content:markArrivals(h.run, live, 15, 5) == false, 'past the grace window it never arrived')
        end)
    end)
end)
