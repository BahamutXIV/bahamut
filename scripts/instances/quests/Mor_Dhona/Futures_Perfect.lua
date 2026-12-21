-----------------------------------
-- Content: SimpleContentMan40602
-- Quest: Futures Perfect phase 15, zone 190
-- Wiki: https://bahamut.miraheze.org/wiki/Futures_Perfect
-- Track three imperials to the juggernaut, outlast its Magitek Cannon and see the centurion withdraw.
-----------------------------------

local contentName = 'SimpleContentMan40602'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.mainScenario.FUTURES_PERFECT

-- Raised until the waiter has played MAN40625. The content never transitions Prog.
local ambushSignal = 'man406ImperialsCornered'

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
-- Retail prints the thirty-minute line at entry (every duty recording, e.g. Do1YA267ZOk 11:30-11:42).
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
-- worldMaster row 25019 "There [is/are] [$E8(1)] [second/seconds] remaining.", which the message enum does not pin.
local secondsRemainingMessageId = 25019
-- Sibling-duty calibration for the 20, 10 and 5 minute reminders.
local reminders =
{
    { bahamut.gameMessage.TIME_REMAINING, 20, at = dutyLimitSeconds - 20 * 60 },
    { bahamut.gameMessage.TIME_REMAINING, 10, at = dutyLimitSeconds - 10 * 60 },
    { bahamut.gameMessage.TIME_REMAINING, 5,  at = dutyLimitSeconds - 5 * 60 },
    { secondsRemainingMessageId,          30, at = dutyLimitSeconds - 30 },
}
-- The imperials set off this long after the entry lines.
local walkStartSeconds = 3
-- 4.5 yalms a tick walks the trail in about 91 s, inside retail's 1:25-1:50 to MAN40625.
local trailStep = 4.5
-- The escorts walk behind the centurion, the hoplomachus last from the man40620 teikoku_hm mark, the
-- label MAN40625 gives 2280003 (xivl-decomp:docs/resource/man406-scene-actor-records.md).
local sagittariusLag = 2.5
local hoplomachusLag = 5.0

-- Calibration after Of Men They Sing: the leash radius, held ten ticks.
local leashDistance = 60.0
local leashTicks = 10
-- The camp trigger's radius 6 plus a margin: an ejection this close lands on the camp marker.
local campTriggerClearance = 8.0

-- worldMaster row 51003 renders "Defeat the enemy group!" unless $E8(2) == 1.
local enemyGroupCount = 3
-- Retail shows the cannon hint about 5 s after the fight banner (6Ofxzx8leF4 3:07 and 3:12).
local cannonHintSeconds = 5
-- From the recordings: impact 8 s after the ring, first 35 s into the fight, then every 50 s.
local cannonWindupMillis = 8000
local cannonWindupSeconds = cannonWindupMillis / 1000
local cannonFirstImpactSeconds = 35
local cannonCadenceSeconds = 50
-- The centurion flees at the next impact after both escorts fall, at most 45 s later.
local fleeCapSeconds = 45
-- About 4 yalms a tick runs the withdrawal in about 31 s.
local fleeStep = 4.0

local stage =
{
    TRACK = 'track',
    AMBUSH = 'ambush',
    FIGHT = 'fight',
    FLEE = 'flee',
    WON = 'won',
}

-- The man40620 PC mark, which is also the public camp trigger's centre.
local landing = { x = -218.470, y = 18.542, z = -666.627, rot = -2.817 }
-- Quest marker 11001903, Camp Revenant's Toll.
local campMarker = { x = -219.000, y = 18.803, z = -680.000 }

-- Battle npc ids from the zone's spawn catalog. lag is the yalms each walks behind the centurion.
local trackSpawns =
{
    { role = 'centurion',   spawnId = bahamut.battleNpcSpawn.MOR_DHONA.IMPERIAL_CENTURION_1,   lag = 0.0 },            -- Imperial Centurion
    { role = 'hoplomachus', spawnId = bahamut.battleNpcSpawn.MOR_DHONA.IMPERIAL_HOPLOMACHUS_1, lag = hoplomachusLag }, -- Imperial Hoplomachus
    { role = 'sagittarius', spawnId = bahamut.battleNpcSpawn.MOR_DHONA.IMPERIAL_SAGITTARIUS_2, lag = sagittariusLag }, -- Imperial Sagittarius
}

function content.onCreate(starterPlayer, contentArea, director)
    local follower = bahamut.trail.new(bahamut.dutyTrails.futuresPerfectField)
    -- The file starts with its last man on the man40620 imperial mark.
    follower.cursor = hoplomachusLag
    local ax, ay, az = bahamut.trail.pointAt(follower, follower.cursor)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,
        stage = stage.TRACK,
        ids = {},
        track = follower,
        flee = nil,
        fleeFinished = false,
        anchor = { x = ax, y = ay, z = az },
        entrySaidAt = nil,
        awayTicks = 0,
        ringUnattackable = false,
        ambushSignalledAt = nil,
        fightStartedAt = nil,
        hintSaid = false,
        juggernautEngaged = false,
        nextWindupAt = nil,
        markerId = nil,
        impactAt = nil,
        escortsDeadAt = nil,
        fleeAt = nil,
        playerReleased = false,
        winSignalledAt = nil,
    }
    content:begin(contentArea, state)

    -- A failed run leaves the ambush flag behind. CampSceneSeen is kept so a retry skips man40620.
    local definition = Quest.getByQuestId(questId)
    if definition ~= nil then
        definition:setFlag(starterPlayer, 'AmbushSeen', false)
    end

    local members = {}
    for _, entry in ipairs(trackSpawns) do
        local mob = getWorldManager().spawnBattleNpcById(entry.spawnId, contentArea)
        if mob ~= nil then
            state.ids[entry.role] = mob.actorId
            mob:changeState(bahamut.actorState.ACTIVE)
            -- Attackable but never killable while they walk (x8IacxNOFKI, aBqHJ1PHj6M).
            mob:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
            members[#members + 1] = mob
        end
    end

    local ring = getWorldManager().spawnBattleNpcById(
        bahamut.battleNpcSpawn.MOR_DHONA.CONTENT_PRIVATE_AREA_RANGE_1, contentArea)
    if ring ~= nil then
        state.ids.ring = ring.actorId
        members[#members + 1] = ring
    end

    -- A data fault only. An eject here would race the quest's own content warp, so the run stays
    -- inert and the owner-left guard ends it once the player leaves.
    if state.ids.centurion == nil then
        state.done = true
        return
    end

    director:addMember(starterPlayer)
    director:addMember(director)
    for i = 1, #members do
        director:addMember(members[i])
    end

    director:startContentGroup()
end

local function despawnMarker(state)
    if state.markerId ~= nil then
        getWorldManager():despawnActor(state.markerId)
        state.markerId = nil
    end
end

-- Before the player's first live tick, the landing is where they stand. An ejection inside the
-- camp trigger's circle would raise the duty ask at once, so it lands on marker 11001903 instead.
-- The hook player handle carries its point only through getPos, indexed from 0.
local function ejectPoint(player)
    local x, y, z, rot = landing.x, landing.y, landing.z, landing.rot
    local pos = player:getPos()
    if pos ~= nil and not (pos[0] == 0 and pos[1] == 0 and pos[2] == 0) then
        x, y, z, rot = pos[0], pos[1], pos[2], pos[3]
    end

    if bahamut.utils.horizontalDistance(x, z, landing.x, landing.z) <= campTriggerClearance then
        return campMarker.x, campMarker.y, campMarker.z, rot
    end

    return x, y, z, rot
end

-- Retail keeps journal 15. A knockout prints 25020, 25005 and 51028 where the player fell
-- (Do1YA267ZOk 14:36). The unbind after them is a CALIBRATION: retail prints it on the Return (V06YaIOWyQw 09:04).
local function failDuty(state, area, player, variant)
    state.done = true
    if variant == 'ko' then
        -- Both actor parameters carry the player, so row 25020 reads "You have been KO'd."
        content:sendLine(area, bahamut.gameMessage.DUTY_FAILED_KO, player, 0, player)
        content:sendLine(area, bahamut.gameMessage.M25_SELECT_RETURN_OPTION_MAIN_MENU)
        attentionMessage(player, bahamut.gameMessage.M51_OBJECTIVES_FAILED)
    end

    content:sendLine(area, bahamut.gameMessage.UNBOUND_FROM_DUTY)
    if variant == 'eject' then
        content:sendLine(area, bahamut.gameMessage.M34_HAVE_LEFT_INSTANCE)
    end

    area:contentFinished()
    if variant == 'eject' then
        local x, y, z, rot = ejectPoint(player)
        getWorldManager():warpToPublicArea(player, x, y, z, rot)
    end

    -- Last, so a marker that never applied cannot cut the finish short.
    despawnMarker(state)
end

-- The retail entry order after the transfer's own 34108. Each objective is a banner and a log line
-- (6Ofxzx8leF4 0:50-1:00, Do1YA267ZOk 11:30-11:42).
local function runEntryLines(state, area, starterPlayer, elapsed)
    if state.entrySaidAt ~= nil then
        return
    end

    state.entrySaidAt = elapsed
    content:sendLine(area, bahamut.gameMessage.BOUND_BY_DUTY)
    attentionMessage(starterPlayer, bahamut.gameMessage.TRACK_TARGET, bahamut.displayName.IMPERIAL_CENTURION_3207001, 1)
    attentionMessage(starterPlayer, bahamut.gameMessage.TIME_REMAINING, dutyLimitMinutes)
end

-- The wall waits out MAN40625 and the pE30 chain: a finish there drops the waiter's parked scene.
local function wallSuspended(state)
    return state.stage == stage.AMBUSH or state.stage == stage.WON
end

local function findActor(actors, actorId)
    if actorId == nil then
        return nil
    end

    for i = 1, #actors do
        local actor = actors[i]
        if actor ~= nil and actor.actorId == actorId then
            return actor
        end
    end

    return nil
end

-- Enmity never decays, so a struck imperial is released every tick and keeps to his orders.
local function releaseTrio(state, mobs)
    for _, entry in ipairs(trackSpawns) do
        local mob = findActor(mobs, state.ids[entry.role])
        if mob ~= nil and mob:isEngaged() then
            mob:clearEnmity()
        end
    end
end

-- Returns the centurion's commanded point, or nil before the walk starts.
local function runTrack(state, mobs, elapsed)
    if state.entrySaidAt == nil or elapsed - state.entrySaidAt < walkStartSeconds then
        return nil
    end

    local follower = state.track
    local x, y, z, rotation, finished = bahamut.trail.advance(follower, trailStep * tickSeconds)
    for _, entry in ipairs(trackSpawns) do
        local mob = findActor(mobs, state.ids[entry.role])
        if mob ~= nil then
            local px, py, pz, protation = bahamut.trail.pointAt(follower, follower.cursor - entry.lag)
            mob:moveTo(px, py, pz, protation, bahamut.actorState.ACTIVE)
        end
    end

    if finished then
        state.stage = stage.AMBUSH
    end

    return { x = x, y = y, z = z }
end

-- The cannon hits every attackable actor in its circle, so the ring leaves the fight on its first live tick.
local function runRing(state, area)
    local ring = findActor(area:getAllies(), state.ids.ring)
    if ring == nil then
        return
    end

    if not state.ringUnattackable then
        state.ringUnattackable = true
        ring:setAttackable(false)
    end

    local at = state.anchor
    ring:moveTo(at.x, at.y, at.z, 0.000, bahamut.actorState.ACTIVE)
end

-- The ring's centre: the trail still ahead while they walk, the trail end in the fight, the
-- withdrawal still ahead while the centurion flees.
local function leashOffset(state, owner)
    if state.stage == stage.TRACK then
        local follower = state.track
        local _, offset = bahamut.trail.project(follower, owner.positionX, owner.positionZ, follower.cursor, follower.length)
        return offset
    elseif state.stage == stage.FLEE then
        local follower = state.flee
        local _, offset = bahamut.trail.project(follower, owner.positionX, owner.positionZ, follower.cursor, follower.length)
        return offset
    end

    local trail = bahamut.dutyTrails.futuresPerfectField
    local trailEnd = trail[#trail]
    return bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, trailEnd.x, trailEnd.z)
end

-- No leash runs while MAN40625 plays or after the win. The remainder of the tick is skipped while away.
local function runLeash(state, area, starterPlayer, owner)
    if state.stage == stage.AMBUSH or state.stage == stage.WON then
        state.awayTicks = 0
        return false
    end

    local away, expired = content:checkLeash(state, area, leashOffset(state, owner), leashDistance, leashTicks)
    if expired then
        failDuty(state, area, starterPlayer, 'eject')
    end

    return away
end

-- MAN40625 has played: the escorts lose their lock, the juggernaut lands and the group turns on the
-- player at full HP and MP (aBqHJ1PHj6M 2:20), with the fight banner (6Ofxzx8leF4 3:07).
local function openFight(state, area, starterPlayer, owner, mobs, elapsed)
    state.stage = stage.FIGHT
    state.fightStartedAt = elapsed
    state.nextWindupAt = elapsed + cannonFirstImpactSeconds - cannonWindupSeconds

    starterPlayer:setHP(starterPlayer:getMaxHP())
    starterPlayer:setMP(starterPlayer.mpMax)
    for _, entry in ipairs(trackSpawns) do
        local mob = findActor(mobs, state.ids[entry.role])
        if mob ~= nil then
            if entry.role ~= 'centurion' then
                mob:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 0)
            end

            bahamut.ally.engageTarget(mob, owner)
        end
    end

    local juggernaut = getWorldManager().spawnBattleNpcById(bahamut.battleNpcSpawn.MOR_DHONA.IMPERIAL_JUGGERNAUT_1, area)
    if juggernaut ~= nil then
        state.ids.juggernaut = juggernaut.actorId
        juggernaut:changeState(bahamut.actorState.ACTIVE)
        -- Never killed and never chasing: the duty only needs its cannon.
        juggernaut:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
        juggernaut:setMod(bahamut.modifier.MOVEMENT_SPEED, 0)
        local contentDirector = area:getContentDirector()
        if contentDirector ~= nil then
            contentDirector:addMember(juggernaut)
        end
    end

    attentionMessage(starterPlayer, bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP,
        bahamut.displayName.IMPERIAL_CENTURION_3207001, enemyGroupCount)
end

-- A spawn handle offers no engage, so the juggernaut joins on its first roster tick, its swing held
-- first: Magitek Cannon is its only attack in every recording (6Ofxzx8leF4 3:15-3:25).
local function runJuggernaut(state, starterPlayer, owner, mobs, elapsed)
    local juggernaut = findActor(mobs, state.ids.juggernaut)
    if juggernaut ~= nil and not state.juggernautEngaged then
        state.juggernautEngaged = true
        juggernaut:setMobMod(bahamut.mobModifier.NO_AUTO_ATTACK, 1)
        bahamut.ally.engageTarget(juggernaut, owner)
    end

    if not state.hintSaid and elapsed - state.fightStartedAt >= cannonHintSeconds then
        state.hintSaid = true
        attentionMessage(starterPlayer, bahamut.gameMessage.USE_ENEMY_COMMAND,
            bahamut.displayName.IMPERIAL_JUGGERNAUT_3202401, 1, bahamut.action.MAGITEK_CANNON)
    end
end

-- The blast point is frozen on the player as the warning ring appears (D57ud5qfi4w, 6Ofxzx8leF4).
local function runCannon(state, area, owner, mobs, elapsed)
    if state.impactAt ~= nil and elapsed >= state.impactAt then
        state.impactAt = nil
        despawnMarker(state)
    end

    if state.nextWindupAt == nil or elapsed < state.nextWindupAt then
        return
    end

    local juggernaut = findActor(mobs, state.ids.juggernaut)
    if juggernaut == nil then
        return
    end

    state.nextWindupAt = state.nextWindupAt + cannonCadenceSeconds
    -- Class 1080056 drawn as the client's man406 marker_bt model.
    local marker = area:spawnActor(bahamut.enpcClass.CANNON_WARNING_MARKER, 'Man406_Cannon_Warning',
        owner.positionX, owner.positionY, owner.positionZ, 0.000, 0)
    state.markerId = marker ~= nil and marker.actorId or nil
    state.impactAt = elapsed + cannonWindupSeconds
    juggernaut:useSkillAt(bahamut.action.MAGITEK_CANNON, owner.positionX, owner.positionY, owner.positionZ,
        cannonWindupMillis)
end

-- Both escorts dead is the only gate, as in every E2-E4 recording. A defeated member drops out
-- of area:getMobs().
local function runEscortDeaths(state, mobs, elapsed)
    if state.escortsDeadAt ~= nil or findActor(mobs, state.ids.hoplomachus) ~= nil or
        findActor(mobs, state.ids.sagittarius) ~= nil then
        return
    end

    state.escortsDeadAt = elapsed
    local nextImpact = state.fightStartedAt + cannonFirstImpactSeconds
    while nextImpact <= elapsed do
        nextImpact = nextImpact + cannonCadenceSeconds
    end

    state.fleeAt = math.min(nextImpact, elapsed + fleeCapSeconds)
end

-- He runs from wherever he stands onto the withdrawal path, still targetable (D57ud5qfi4w 03:16-04:20).
-- A recorded divergence: the Imperial Secutor (2280001) and Imperial Signifer (2280007) that attack the player
-- in six of thirteen retail flights (lLxsYEc8Fb8 11:06-11:24) are not spawned.
local function startFlee(state, starterPlayer, mobs)
    local centurion = findActor(mobs, state.ids.centurion)
    if centurion == nil then
        return
    end

    local corners = { { x = centurion.positionX, y = centurion.positionY, z = centurion.positionZ } }
    for _, corner in ipairs(bahamut.dutyTrails.futuresPerfectFlee) do
        corners[#corners + 1] = corner
    end

    state.flee = bahamut.trail.new(corners)
    state.stage = stage.FLEE
    centurion:clearEnmity()
    attentionMessage(starterPlayer, bahamut.gameMessage.M50_ENEMY_ATTEMPTING_FLEE,
        bahamut.displayName.IMPERIAL_CENTURION_3207001, 1)
end

-- Returns the centurion's commanded point.
local function runFlee(state, mobs)
    local x, y, z, rotation, finished = bahamut.trail.advance(state.flee, fleeStep * tickSeconds)
    local centurion = findActor(mobs, state.ids.centurion)
    if centurion ~= nil then
        if centurion:isEngaged() then
            centurion:clearEnmity()
        end

        centurion:moveTo(x, y, z, rotation, bahamut.actorState.ACTIVE)
    end

    state.fleeFinished = finished
    return { x = x, y = y, z = z }
end

-- Every hostile stands down before the win and stays down, so no blow lands during the pE30 chain.
local function runWin(state, starterPlayer, owner, mobs, elapsed)
    if state.stage == stage.FLEE and state.fleeFinished then
        local fleeTrail = bahamut.dutyTrails.futuresPerfectFlee
        local fleeEnd = fleeTrail[#fleeTrail]
        if bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, fleeEnd.x, fleeEnd.z) <= leashDistance then
            state.stage = stage.WON
        end
    end

    if state.stage ~= stage.WON then
        return
    end

    for i = 1, #mobs do
        local mob = mobs[i]
        if mob ~= nil and mob:isEngaged() then
            mob:clearEnmity()
        end
    end

    if not state.playerReleased then
        state.playerReleased = true
        if owner.target ~= nil then
            starterPlayer:disengage()
        end
    end

    content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentMan40602.winSignal, elapsed)
    despawnMarker(state)
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    -- First, so a copy its owner left ends in whatever stage its run is.
    if content:ownerLeft(starterPlayer, area) then return end

    local state = content:runOf(area)
    if not state or state.done then return end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    -- A solo knockout fails the duty at once (Do1YA267ZOk 14:36), and area:getPlayers() skips a dead player.
    if starterPlayer:isDead() then
        failDuty(state, area, starterPlayer, 'ko')
        return
    end

    -- A roster entry carries only positions and the attack target, so quest state uses starterPlayer.
    local owner = content:firstPlayer(area)

    -- Pre-apply tick: the landing reaches the session on a later tick.
    if not owner or not bahamut.utils.hasLivePosition(owner) then return end

    -- The Prog is 20 for the whole live run. The waiter's exit moves it to 25.
    local definition = Quest.getByQuestId(questId)
    if definition == nil or definition:getProg(starterPlayer) ~= 20 then return end

    if elapsed >= dutyLimitSeconds and not wallSuspended(state) then
        failDuty(state, area, starterPlayer, 'eject')
        return
    end

    runEntryLines(state, area, starterPlayer, elapsed)

    -- The reminders keep to the wall: one crossed in MAN40625 prints on the first fight tick, none after the win.
    if not wallSuspended(state) then
        content:sendReminders(state, area, elapsed, reminders)
    end

    local mobs = area:getMobs()
    if state.stage == stage.TRACK then
        releaseTrio(state, mobs)
        state.anchor = runTrack(state, mobs, elapsed) or state.anchor
    elseif state.stage == stage.AMBUSH then
        releaseTrio(state, mobs)
        if definition:getFlag(starterPlayer, 'AmbushSeen') then
            openFight(state, area, starterPlayer, owner, mobs, elapsed)
        else
            content:raiseWithResend(state, 'ambushSignalledAt', ambushSignal, elapsed)
        end
    elseif state.stage == stage.FIGHT then
        runJuggernaut(state, starterPlayer, owner, mobs, elapsed)
        runCannon(state, area, owner, mobs, elapsed)
        runEscortDeaths(state, mobs, elapsed)
        if state.fleeAt ~= nil and elapsed >= state.fleeAt then
            startFlee(state, starterPlayer, mobs)
        end
    elseif state.stage == stage.FLEE then
        runCannon(state, area, owner, mobs, elapsed)
        state.anchor = runFlee(state, mobs)
    end

    runRing(state, area)
    if runLeash(state, area, starterPlayer, owner) then
        return
    end

    runWin(state, starterPlayer, owner, mobs, elapsed)
end

-- Reached only through zone:contentFailed(), which the GM instance command sends.
function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state and not state.done then
        failDuty(state, contentArea, player, 'eject')
    end
end

return content
