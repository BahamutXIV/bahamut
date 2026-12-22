-----------------------------------
-- Content
-- Framework class for content duties. A duty file builds a content object
-- with Instance:new{ name = ..., onCreate = ..., ... } and returns it; native
-- calls its hooks as plain functions, so the object carries them as raw fields.
-- Run state is keyed by area.runId, which native assigns once per run and
-- keeps across a Behest host transfer. It lives in bahamut.content, so a
-- reloaded duty chunk finds the runs its predecessor began.
-----------------------------------

bahamut = bahamut or {}
bahamut.content = bahamut.content or {}
bahamut.content.runs = bahamut.content.runs or {}
bahamut.content.byActor = bahamut.content.byActor or {}
bahamut.content.newest = bahamut.content.newest or {}
bahamut.content.declared = bahamut.content.declared or {}

-- Seconds between repeats of a raised signal until its waiter takes it.
local resendSeconds = 5

Content = Content or {}
Content.__index = Content

-- A subclass sets scope = 'privateArea' when the owner stands in the duty's
-- private area. Without it the run is in place in the public zone, where the
-- owner is always present.

-- Declares the traits native reads when it creates an area of this name:
-- script (path used as given), exclusive, tickBeforeArrival, noTrusts.
function Content.declare(areaName, traits)
    if type(areaName) ~= 'string' or type(traits) ~= 'table' then
        error('Content.declare needs an area name and a traits table', 2)
    end

    bahamut.content.declared[areaName] = traits
end

function Content:extend(fields)
    local subclass = fields or {}
    subclass.__index = subclass
    return setmetatable(subclass, { __index = self })
end

-- Native looks hooks up with rawget on the returned table and calls them
-- without a receiver, so the default onDestroy is a closure over the object.
function Content:new(fields)
    local class = self
    local content = setmetatable(fields or {}, class)
    if rawget(content, 'onDestroy') == nil then
        rawset(content, 'onDestroy', function(player, area, director)
            return class.onDestroy(content, player, area, director)
        end)
    end

    return content
end

-- Records the state of the run this area starts. A state with an ownerId
-- makes this the owner's newest run of this content name.
function Content:begin(area, state)
    if area == nil or area.runId == nil or area.runId == 0 then
        error('Content:begin needs a registered area', 2)
    end

    state = state or {}
    state.runId = area.runId
    bahamut.content.runs[area.runId] = state
    if state.ownerId ~= nil then
        local byOwner = bahamut.content.newest[self.name]
        if byOwner == nil then
            byOwner = {}
            bahamut.content.newest[self.name] = byOwner
        end

        byOwner[state.ownerId] = area.runId
    end

    return state
end

-- The area's live run, or nil. A run the owner superseded with a newer
-- attempt of the same content stays inert, so its older area cannot drive or
-- fail the newer run.
function Content:runOf(area)
    if area == nil or area.runId == nil then
        return nil
    end

    local run = bahamut.content.runs[area.runId]
    if run ~= nil and run.ownerId ~= nil then
        local byOwner = bahamut.content.newest[self.name]
        if byOwner == nil or byOwner[run.ownerId] ~= area.runId then
            return nil
        end
    end

    return run
end

function Content:forgetActor(run, actorId)
    -- Actor ids return to the pool when a slot is released, so a stale run
    -- must not erase a later run's entry.
    if bahamut.content.byActor[actorId] == run then
        bahamut.content.byActor[actorId] = nil
    end

    if run.trackedActorIds ~= nil then
        run.trackedActorIds[actorId] = nil
    end
end

-- Ends the run's bookkeeping. Safe to repeat.
function Content:clearRun(run)
    if run == nil then
        return
    end

    run.done = true
    if run.trackedActorIds ~= nil then
        for actorId in pairs(run.trackedActorIds) do
            self:forgetActor(run, actorId)
        end
    end

    if run.runId ~= nil and bahamut.content.runs[run.runId] == run then
        bahamut.content.runs[run.runId] = nil
    end

    local byOwner = bahamut.content.newest[self.name]
    if run.ownerId ~= nil and byOwner ~= nil and byOwner[run.ownerId] == run.runId then
        byOwner[run.ownerId] = nil
    end
end

function Content:track(run, actorId)
    run.trackedActorIds = run.trackedActorIds or {}
    run.trackedActorIds[actorId] = true
    bahamut.content.byActor[actorId] = run
end

function Content.actorRun(actorId)
    return bahamut.content.byActor[actorId]
end

-- The default teardown: finish and abort both reach it through native.
function Content:onDestroy(_player, area, _director)
    -- The raw entry, so a superseded run is cleared too.
    self:clearRun(area.runId ~= nil and bahamut.content.runs[area.runId] or nil)
end

-- The abort hooks below are closures over the object, since native calls hooks
-- without a receiver. A duty assigns one: content.onAbort = content:clearOnAbort().

-- An abort that only ends the run's bookkeeping.
function Content:clearOnAbort()
    local content = self
    return function(_player, contentArea, _director)
        content:clearRun(content:runOf(contentArea))
    end
end

-- No hook runs when a Return or a teleport carries the owner out, and a newer
-- attempt shares this content name, so only the owner's newest run counts.
function Content:ownerPresent(player, area)
    if self:runOf(area) == nil then
        return false
    end

    if self.scope ~= 'privateArea' then
        return true
    end

    local privateArea = player:getPrivateArea()
    return privateArea ~= nil and privateArea.name == self.name
end

-- The owner is elsewhere, so a phase write, message or warp would land on
-- their new place.
function Content:finishWithoutOwner(player, area)
    local run = self:runOf(area)
    if run then
        run.done = true
    end

    area:contentFinished()
end

-- Ends the area at once when the player is not in this duty's private area,
-- with no run lookup and no message: the tick's audience no longer holds the
-- player. Returns true when it finished the area.
function Content:ownerLeft(player, area)
    local privateArea = player:getPrivateArea()
    if privateArea ~= nil and privateArea.name == self.name then
        return false
    end

    area:contentFinished()
    return true
end

-- The run's own quest handle; an abandon and re-add leaves a new run this duty
-- must not touch.
function Content:questHeld(run)
    return run ~= nil and run.quest ~= nil and run.quest:isValid()
end

-- Repeat a signal until the parked waiter consumes it.
function Content:raiseWithResend(run, field, signal, elapsed)
    local raisedAt = run[field]
    if raisedAt == nil then
        run[field] = elapsed
        sendSignal(signal)
        return
    end

    local since = elapsed - raisedAt
    if since > 0 and math.floor(since) % resendSeconds == 0 then
        sendSignal(signal)
    end
end

-- A system line from the world master.
function Content:sendLine(area, messageId, ...)
    area:sendGameMessage(getWorldMaster().actorId, messageId, bahamut.messageType.SYSTEM, ...)
end

-- Sends each line of a list once, in list order, when clock reaches its at. A
-- line is { messageId, arg, ..., at = seconds }.
local function sendDueLines(content, run, sentField, area, clock, lines)
    local sent = run[sentField]
    if sent == nil then
        sent = {}
        run[sentField] = sent
    end

    for index, line in ipairs(lines) do
        if not sent[index] and clock >= (line.at or 0) then
            sent[index] = true
            content:sendLine(area, unpack(line))
        end
    end
end

-- A line's at counts from the first call, recorded in run.entryAt.
function Content:sendEntryLines(run, area, elapsed, lines)
    run.entryAt = run.entryAt or elapsed
    sendDueLines(self, run, 'entryLinesSent', area, elapsed - run.entryAt, lines)
end

-- A line's at counts from the start of the run. The default list is the
-- Cadence the duties share on a 30-minute limit.
function Content:sendReminders(run, area, elapsed, reminders)
    if reminders == nil then
        local timeRemaining = bahamut.gameMessage.TIME_REMAINING
        reminders =
        {
            { timeRemaining, 20, at = 600 },
            { timeRemaining, 10, at = 1200 },
            { timeRemaining, 5,  at = 1500 },
        }
    end

    sendDueLines(self, run, 'remindersSent', area, elapsed, reminders)
end

-- The 51003 objective of a wave { leader, group, spawns }. The row renders
-- 'Defeat the enemy group!' unless its count is 1
-- (xivl-client-data:manifests/tables.json worldMaster.csv row 51003).
function Content:sendWaveObjective(area, wave)
    self:sendLine(area, bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, wave.leader, wave.group and #wave.spawns or 1)
end

-- Counts ticks the owner stands past limit, warning on the first and resetting
-- when they return. Returns whether they are away, and whether they have been
-- away for ticks.
function Content:checkLeash(run, area, offset, limit, ticks)
    if offset <= limit then
        run.awayTicks = 0
        return false, false
    end

    run.awayTicks = run.awayTicks + 1
    if run.awayTicks == 1 then
        self:sendLine(area, bahamut.gameMessage.LEAVING_INSTANCE)
    end

    return true, run.awayTicks >= ticks
end

-- True when the owner is not in this run's area. contentFinished resets the
-- session's HP lock and content party, so the area closes only once they stand
-- in no private area.
function Content:closeIfOwnerGone(player, area)
    if self:ownerPresent(player, area) then
        return false
    end

    if player:getPrivateArea() == nil then
        self:finishWithoutOwner(player, area)
    end

    return true
end

-- The unbind line, the area's close, then the landing when there is one.
function Content:finishRun(run, area, player, landing)
    run.done = true
    self:sendLine(area, bahamut.gameMessage.UNBOUND_FROM_DUTY)
    area:contentFinished()
    if landing ~= nil then
        getWorldManager():warpToPublicArea(player, landing.x, landing.y, landing.z, landing.rot)
    end
end

function Content:spawnActive(area, spawnId)
    local mob = getWorldManager().spawnBattleNpcById(spawnId, area)
    if mob ~= nil then
        mob:changeState(bahamut.actorState.ACTIVE)
    end

    return mob
end

function Content:firstPlayer(area)
    for player in area:getPlayers() do
        return player
    end

    return nil
end

-- A defeated actor drops out of area:getMobs(), so the live ones are the listed
-- ids still present there.
function Content:selectMobs(mobs, actorIds)
    local wanted = {}
    for _, actorId in ipairs(actorIds) do
        wanted[actorId] = true
    end

    local live = {}
    for _, mob in ipairs(mobs) do
        if wanted[mob.actorId] then
            live[#live + 1] = mob
        end
    end

    return live
end

function Content:findMob(mobs, actorId)
    for _, mob in ipairs(mobs) do
        if mob.actorId == actorId then
            return mob
        end
    end

    return nil
end

function Content:mobsById(mobs)
    local byId = {}
    for _, mob in ipairs(mobs) do
        byId[mob.actorId] = mob
    end

    return byId
end

-- Wave tracking on run.members, keyed by actor id: { seen, engaged }.

-- Spawns waves[index] and makes it the tracked wave; nil when any spawn is refused.
function Content:spawnWave(run, area, waves, index, elapsed)
    local mobs = {}
    for _, spawnId in ipairs(waves[index]) do
        local mob = self:spawnActive(area, spawnId)
        if mob == nil then
            return nil
        end

        mobs[#mobs + 1] = mob
    end

    run.wave = index
    run.waveStartedAt = elapsed
    run.clearedAt = nil
    run.members = {}
    for _, mob in ipairs(mobs) do
        run.members[mob.actorId] = { seen = false, engaged = false }
    end

    return mobs
end

-- The next wave joins the running content group; false when a spawn is refused.
function Content:sendNextWave(run, area, waves, elapsed)
    local mobs = self:spawnWave(run, area, waves, run.wave + 1, elapsed)
    if mobs == nil then
        return false
    end

    local director = area:getContentDirector()
    for _, mob in ipairs(mobs) do
        director:addMember(mob)
    end

    return true
end

-- The tracked wave's members still standing; each one found is marked seen.
function Content:presentMembers(run, mobs)
    local present = {}
    for _, mob in ipairs(mobs) do
        local member = run.members[mob.actorId]
        if member ~= nil then
            member.seen = true
            present[#present + 1] = mob
        end
    end

    return present
end

-- A defeated member drops out of area:getMobs(). A wave spawns in one tick, so
-- one sighting or the grace period proves an absent member was killed, not
-- unapplied.
function Content:waveDefeated(run, elapsed, graceSeconds)
    for _, member in pairs(run.members) do
        if member.seen then
            return true
        end
    end

    return elapsed - run.waveStartedAt >= graceSeconds
end

-- A content mob never aggroes on its own, so each one is sent at the owner once.
function Content:engageMembers(run, mobs, owner)
    for _, mob in pairs(mobs) do
        local member = run.members[mob.actorId]
        if not member.engaged then
            member.engaged = true
            bahamut.ally.engageTarget(mob, owner)
        end
    end
end

function Content:engageWave(run, area, present, elapsed, delaySeconds)
    if elapsed - run.waveStartedAt < delaySeconds then
        return
    end

    local owner = self:firstPlayer(area)
    if owner ~= nil then
        self:engageMembers(run, present, owner)
    end
end

-- Kill targets on run.targets (actor ids in spawn order), run.defeated.

-- False when any spawn is refused.
function Content:spawnTargets(run, area, director, spawnIds)
    run.targets = {}
    run.defeated = {}
    for _, spawnId in ipairs(spawnIds) do
        local mob = self:spawnActive(area, spawnId)
        if mob == nil then
            return false
        end

        run.targets[#run.targets + 1] = mob.actorId
        director:addMember(mob)
    end

    return true
end

-- Whether a target still stands. Resolved after the queued spawn, because its
-- provisional handle does not survive publication. A kill before the first tick
-- also counts, while removal alone does not.
function Content:targetsRemain(run, player, alive)
    local remaining = false
    for _, actorId in ipairs(run.targets) do
        if not run.defeated[actorId] then
            if alive[actorId] then
                remaining = true
            else
                local target = player:getActorInInstance(actorId)
                if target and target:getHP() == 0 then
                    run.defeated[actorId] = true
                else
                    remaining = true
                end
            end
        end
    end

    return remaining
end

-- Keyed roster members on run.members: { key, seen, engaged, spawnedAt }. A
-- spawn that never reaches the roster inside the grace window fails the duty.

-- Spawns one roster member and remembers it until the roster shows it.
function Content:spawnMember(run, area, director, spawnId, key, elapsed)
    local mob = self:spawnActive(area, spawnId)
    if mob == nil then
        return nil
    end

    director:addMember(mob)
    run.members[mob.actorId] = { key = key, seen = false, engaged = false, spawnedAt = elapsed }
    return mob
end

-- Live members by actor id, a count per key, and one member per key. allies is optional.
function Content:readRoster(run, mobs, allies)
    local live = {}
    local counts = {}
    local byKey = {}
    for _, list in ipairs({ mobs, allies }) do
        for _, mob in ipairs(list) do
            local member = run.members[mob.actorId]
            if member ~= nil then
                live[mob.actorId] = mob
                counts[member.key] = (counts[member.key] or 0) + 1
                byKey[member.key] = mob
            end
        end
    end

    return live, counts, byKey
end

-- Marks arrivals; false when a spawned member never showed up.
function Content:markArrivals(run, live, elapsed, graceSeconds)
    for actorId, member in pairs(run.members) do
        if live[actorId] ~= nil then
            member.seen = true
        elseif not member.seen and (elapsed - member.spawnedAt) >= graceSeconds then
            return false
        end
    end

    return true
end

function Content:anyPending(run)
    for _, member in pairs(run.members) do
        if not member.seen then
            return true
        end
    end

    return false
end

-- Encounter timers on run.timers, entries { at, ... } written by the encounter
-- against its own clock. Splits off what is due before any of it runs, so a step
-- may schedule more without disturbing this pass.
function Content:takeDueTimers(run, now)
    local due = {}
    local pending = {}
    for _, timer in ipairs(run.timers) do
        if timer.at <= now then
            due[#due + 1] = timer
        else
            pending[#pending + 1] = timer
        end
    end

    run.timers = pending
    return due
end

-- An encounter actor: joins the director, takes the guard and each mob modifier
-- at 1, and is tracked by this run.
function Content:spawnGuarded(run, area, director, spawnId, guard, mobModifiers)
    local mob = getWorldManager().spawnBattleNpcById(spawnId, area)
    if mob == nil then
        return nil
    end

    director:addMember(mob)
    mob:setSubStatGuard(guard)
    for _, modifier in ipairs(mobModifiers) do
        mob:setMobMod(modifier, 1)
    end

    self:track(run, mob.actorId)
    return mob
end

-- Makes a spawned encounter actor an untouchable helper that neither attacks nor moves.
function Content:makeHelper(mob)
    mob:setMobMod(bahamut.mobModifier.NO_AUTO_ATTACK, 1)
    mob:setMobMod(bahamut.mobModifier.NO_MOVE, 1)
    mob:setAttackable(false)
    mob:setTargetable(false)
end

-- area:getPlayers() is an iterator natively and area:getMobs() a list; a sandbox
-- may answer either, or nil.
function Content:listOf(roster)
    if type(roster) == 'function' then
        local list = {}
        for entry in roster do
            list[#list + 1] = entry
        end

        return list
    end

    return roster or {}
end

function Content:livePlayers(area)
    local players = {}
    for _, player in ipairs(self:listOf(area:getPlayers())) do
        if bahamut.utils.hasLivePosition(player) then
            players[#players + 1] = player
        end
    end

    return players
end

Instance = Instance or Content:extend({})
Instance.scope = 'privateArea'

-- The common failure: restores the quest's retry phase while the run still holds
-- it, then closes and, on eject, lands the owner at publicEject. The object
-- carries questActorId, retryPhase and publicEject. The phase write precedes the
-- unbind line.
function Instance:failRun(run, area, player, eject)
    if self:questHeld(run) then
        area:setQuestPhase(self.questActorId, self.retryPhase)
    end

    self:finishRun(run, area, player, eject and self.publicEject or nil)
end

-- An abort that fails a live run through failRun with eject. An owner who
-- left the private area only closes the area.
function Instance:failOnAbort()
    local content = self
    return function(player, contentArea, _director)
        local state = content:runOf(contentArea)
        if state and state.done then return end

        -- The native abort has already cleared the session's parked waits.
        if content:ownerPresent(player, contentArea) then
            content:failRun(state, contentArea, player, true)
        else
            content:finishWithoutOwner(player, contentArea)
        end
    end
end

-- The same for a duty whose area closes first when no player is left in any
-- private area.
function Instance:failOnAbortUnlessGone()
    local content = self
    return function(player, area)
        local state = content:runOf(area)
        if state == nil or state.done then return end

        if not content:closeIfOwnerGone(player, area) then
            content:failRun(state, area, player, true)
        end
    end
end

return Content
