-----------------------------------
-- Duty
-- Ally rules for scripted duties: allies and escorts spawned into a content
-- area, the opening battle's hold, pack pull, tank taunt and retarget, assist
-- for allies that fight on their own, escort follow, and the ally death hook.
--
-- CALIBRATION: no retail capture states the rule values below.
-----------------------------------

bahamut = bahamut or {}
bahamut.duty = bahamut.duty or {}

local duty = bahamut.duty

duty.rules =
{
    -- An ally with nothing to fight picks a foe within this many yalms.
    assistRange = 40,
    -- Enmity a pulled foe holds on the tank, and the multiple the taunt adds.
    packEnmity = 5000,
    tauntMultiple = 4,
    pullSeconds = 1.5,
    -- Opening battle allies deal half damage and cannot fall below 1 HP.
    allyDamagePercent = -50,
    allyHpFloor = 1,
    casterStandback = 6,
    allySpeed = 8,
    escortGap = 5,
    escortStep = 6,
}

local Duty = {}
Duty.__index = Duty

local function listOf(roster)
    if type(roster) == 'function' then
        local list = {}
        for entry in roster do
            list[#list + 1] = entry
        end

        return list
    end

    return roster or {}
end

local function distance(a, b)
    return bahamut.utils.horizontalDistance(a.positionX, a.positionZ, b.positionX, b.positionZ)
end

-- The nearest of candidates to actor, or nil when none stands at a live position
-- within range.
local function nearest(actor, candidates, range)
    local best = nil
    local bestDistance = nil
    for _, candidate in ipairs(candidates) do
        if bahamut.utils.hasLivePosition(candidate) then
            local d = distance(actor, candidate)
            if (range == nil or d <= range) and (bestDistance == nil or d < bestDistance) then
                best = candidate
                bestDistance = d
            end
        end
    end

    return best
end

-- A duty keeps its own state; new takes options:
--   opening     adopt the roster's allies and run the opening battle
--   tankClassId opening only: the roster ally that tanks, by actor class
--   onAllyDeath fun(duty, entry) once for each registered ally that leaves the roster
function duty.new(options)
    options = options or {}
    return setmetatable(
        {
            entries = {},
            order = {},
            allyAggressive = true,
            opening = options.opening == true,
            tankClassId = options.tankClassId,
            onAllyDeath = options.onAllyDeath,
            pullSeconds = duty.rules.pullSeconds,
            linked = {},
            foes = {},
        }, Duty)
end

function Duty:entryOf(actor)
    return self.entries[actor.actorId]
end

local function setHold(actor, held)
    local value = held and 1 or 0
    actor:setMobMod(bahamut.mobModifier.NO_AUTO_ATTACK, value)
    actor:setMobMod(bahamut.mobModifier.NO_CAST, value)
end

-- Gives an ally its rule mods once. nil leaves a mod alone.
local function applyRules(actor, entry)
    if entry.applied then
        return
    end

    entry.applied = true
    if entry.damagePercent ~= nil then
        actor:setMod(bahamut.modifier.AUTO_ATTACK_DAMAGE, entry.damagePercent)
    end

    if entry.hpFloor ~= nil then
        actor:setMod(bahamut.modifier.MINIMUM_HP_LOCK, entry.hpFloor)
    end
end

-- Tracks an ally already in the area. options: damagePercent, hpFloor.
function Duty:register(actor, options)
    options = options or {}
    local entry = self.entries[actor.actorId]
    if entry == nil then
        entry = { actorId = actor.actorId, actorClassId = actor.actorClassId, escort = false }
        self.entries[actor.actorId] = entry
        self.order[#self.order + 1] = entry
    end

    entry.damagePercent = options.damagePercent
    entry.hpFloor = options.hpFloor
    entry.applied = false
    applyRules(actor, entry)
    return entry
end

-- Spawns a roster ally from the zone's battle NPC catalog. options: level,
-- classId, displayName, damagePercent, hpFloor. nil when the spawn is refused.
function Duty:spawnAlly(spawnId, area, options)
    options = options or {}
    local actor = getWorldManager().spawnBattleNpcById(spawnId, area, options.classId, options.displayName, options.level)
    if actor == nil then
        return nil
    end

    self:register(actor, options)
    return actor
end

-- Spawns a foe at the level the options name. nil when the spawn is refused.
function Duty:spawnEnemy(spawnId, area, options)
    options = options or {}
    return getWorldManager().spawnBattleNpcById(spawnId, area, nil, options.displayName, options.level)
end

-- An escort never fights and walks behind its leader.
function Duty:spawnEscort(spawnId, area, leader, gap, options)
    local actor = self:spawnAlly(spawnId, area, options)
    if actor == nil then
        return nil
    end

    local entry = self:entryOf(actor)
    entry.escort = true
    setHold(actor, true)
    self:setEscortFollow(actor, leader, gap)
    return actor
end

-- leader may be a player or another escort, which chains the follow.
function Duty:setEscortFollow(escort, leader, gap)
    local entry = self:entryOf(escort)
    entry.leaderId = leader.actorId
    entry.gap = math.max(1, gap or duty.rules.escortGap)
end

-- The tank takes the pack when the first foe is hit, and the taunt lands after seconds.
function Duty:setTank(ally, seconds)
    self.tankId = ally.actorId
    self.pullSeconds = seconds or duty.rules.pullSeconds
end

function Duty:setAllyAggressive(aggressive)
    self.allyAggressive = aggressive ~= false
end

-- Allies without a registered entry fight by the opening rules.
function Duty:adoptRoster(allies)
    for _, ally in ipairs(allies) do
        if self.entries[ally.actorId] == nil then
            self:register(ally, { damagePercent = duty.rules.allyDamagePercent, hpFloor = duty.rules.allyHpFloor })
        else
            applyRules(ally, self.entries[ally.actorId])
        end

        local entry = self.entries[ally.actorId]
        if self.tankClassId ~= nil and ally.actorClassId == self.tankClassId then
            self.tankId = ally.actorId
        end

        entry.seen = true
    end
end

-- A registered ally that was on the roster and left it has fallen.
function Duty:checkDeaths(allies)
    local live = {}
    for _, ally in ipairs(allies) do
        live[ally.actorId] = true
    end

    for _, entry in ipairs(self.order) do
        if entry.seen and not entry.dead and not live[entry.actorId] then
            entry.dead = true
            if self.onAllyDeath ~= nil then
                self.onAllyDeath(self, entry)
            end
        elseif live[entry.actorId] then
            entry.seen = true
        end
    end
end

function Duty:followEscorts(allies, players)
    local byId = {}
    for _, actor in ipairs(allies) do
        byId[actor.actorId] = actor
    end

    for _, actor in ipairs(players) do
        byId[actor.actorId] = actor
    end

    for _, entry in ipairs(self.order) do
        local escort = byId[entry.actorId]
        local leader = entry.escort and byId[entry.leaderId] or nil
        if escort ~= nil and leader ~= nil and bahamut.utils.hasLivePosition(escort) and bahamut.utils.hasLivePosition(leader) then
            bahamut.ally.follow(escort, leader, entry.gap, duty.rules.escortStep)
        end
    end
end

-- A foe that is hurt or engaged already has someone's hate.
local function hasHate(foe)
    return foe:isEngaged() or foe.hp < foe.hpMax
end

-- Allies that fight on their own: the nearest foe that has hate, else the
-- nearest foe in range when allies are aggressive.
function Duty:assistAllies(mobs, allies)
    local hated = {}
    for _, foe in ipairs(mobs) do
        if hasHate(foe) then
            hated[#hated + 1] = foe
        end
    end

    for _, ally in ipairs(allies) do
        local entry = self.entries[ally.actorId]
        if entry ~= nil and not entry.escort and not ally:isEngaged() and bahamut.utils.hasLivePosition(ally) then
            local pick = nearest(ally, hated, nil)
            if pick == nil and self.allyAggressive then
                pick = nearest(ally, mobs, duty.rules.assistRange)
            end

            if pick ~= nil then
                ally:engage(pick)
            end
        end
    end
end

-- Foes that stood in the last roster and fell. A defeated foe leaves the roster
-- but its handle still reads 0 HP; a despawned one keeps its HP.
function Duty:foeFell(mobs)
    local now = {}
    for _, mob in ipairs(mobs) do
        now[mob.actorId] = mob
    end

    local fell = false
    for actorId, foe in pairs(self.foes) do
        if now[actorId] == nil and foe.hp == 0 then
            fell = true
        end
    end

    self.foes = now
    return fell
end

-- Idle allies turn on the nearest foe left. Not for allies already in a fight.
function Duty:retargetAllies(mobs, allies)
    for _, ally in ipairs(allies) do
        local entry = self.entries[ally.actorId]
        if entry ~= nil and not entry.escort and not ally:isEngaged() and bahamut.utils.hasLivePosition(ally) then
            local pick = nearest(ally, mobs, nil)
            if pick ~= nil then
                ally:engage(pick)
            end
        end
    end
end

-- Every foe turns on the tank at pack enmity, and the first foe hit takes the
-- taunt once the pull delay passes. Needs a tank and self.pullAt.
function Duty:packPull(now, mobs, allies)
    local tank = nil
    for _, ally in ipairs(allies) do
        if ally.actorId == self.tankId then
            tank = ally
        end
    end

    if tank == nil then
        return
    end

    local rules = duty.rules
    for _, mob in ipairs(mobs) do
        if not self.linked[mob.actorId] or not mob:isEngaged() then
            self.linked[mob.actorId] = true
            mob:engage(tank)
            mob:addBaseEnmity(tank, rules.packEnmity)
        end
    end

    if self.taunted or now - self.pullAt < self.pullSeconds then
        return
    end

    for _, mob in ipairs(mobs) do
        if mob.actorId == self.pulledId then
            self.taunted = true
            mob:addBaseEnmity(tank, rules.packEnmity * rules.tauntMultiple)
            tank:engage(mob)
            tank:addBaseEnmity(mob, rules.packEnmity)
            return
        end
    end
end

local function leaderOf(players)
    for _, player in ipairs(players) do
        if player ~= nil and player:isEngaged() and player.target then
            return player
        end
    end

    return nil
end

local function anyHurt(mobs)
    for _, mob in ipairs(mobs) do
        if mob.hp < mob.hpMax then
            return true
        end
    end

    return false
end

-- The opening battle. Allies hold their swings and spells until a player lands
-- the first blow, close in meanwhile, then every foe turns on the tank.
function Duty:updateOpening(now, players, mobs, allies)
    if #mobs == 0 then
        return
    end

    local rules = duty.rules
    if not self.phase then
        for _, ally in ipairs(allies) do
            setHold(ally, true)
            ally:setMobMod(bahamut.mobModifier.STANDBACK_RANGE, rules.casterStandback)
        end

        self.phase = 'waiting'
    end

    local leader = leaderOf(players)
    if self.phase == 'waiting' then
        -- A caster lands a blow without ever turning auto-attack on.
        if not leader and not anyHurt(mobs) then
            return
        end

        self.phase = 'closing'
    end

    local pulled = nil
    if self.phase == 'closing' then
        for _, mob in ipairs(mobs) do
            if hasHate(mob) then
                pulled = mob
                self.phase = 'fighting'
                self.pullAt = now
                self.pulledId = mob.actorId
                break
            end
        end

        if self.phase == 'fighting' then
            for _, ally in ipairs(allies) do
                setHold(ally, false)
            end
        end
    end

    if self.phase == 'fighting' then
        self:packPull(now, mobs, allies)
    end

    local fell = self:foeFell(mobs)
    local focus = nil
    if leader and not fell then
        for _, mob in ipairs(mobs) do
            if mob.actorId == leader.target then
                focus = mob
                break
            end
        end
    end

    for _, ally in ipairs(allies) do
        if not ally:isEngaged() then
            ally:setMod(bahamut.modifier.MOVEMENT_SPEED, rules.allySpeed)
            local pick = focus
            if pick == nil and bahamut.utils.hasLivePosition(ally) then
                pick = nearest(ally, mobs, nil)
            end

            ally:engage(pick or mobs[1])
        end
    end
end

-- One duty tick. players and allies may be iterators or lists; mobs are the
-- live foes. now is the run clock in seconds.
function Duty:update(now, players, mobs, allies)
    now = now or 0
    players = listOf(players)
    mobs = listOf(mobs)
    allies = listOf(allies)

    if self.opening then
        self:adoptRoster(allies)
    end

    self:checkDeaths(allies)
    self:followEscorts(allies, players)

    if self.opening then
        self:updateOpening(now, players, mobs, allies)
        return
    end

    if self.tankId ~= nil and self.pullAt == nil then
        for _, mob in ipairs(mobs) do
            if hasHate(mob) then
                self.pullAt = now
                self.pulledId = mob.actorId
                break
            end
        end
    end

    if self.pullAt ~= nil then
        self:packPull(now, mobs, allies)
    end

    local fell = self:foeFell(mobs)
    self:assistAllies(mobs, allies)
    if fell then
        self:retargetAllies(mobs, allies)
    end
end
