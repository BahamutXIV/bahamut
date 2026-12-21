-----------------------------------
-- Content: SimpleContentMan40201
-- Quest: Of Men They Sing phase 5, zone 151
-- Wiki: https://bahamut.miraheze.org/wiki/Of_Men_They_Sing
-- Follow the Path companion through the Nine Ivies gullies to the wounded scout and drive off two bloodhounds.
-----------------------------------

local contentName = 'SimpleContentMan40201'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local text = bahamut.questText.ofMenTheySing
local questId = bahamut.quest.mainScenario.OF_MEN_THEY_SING

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
-- Retail prints the thirty-minute line at entry (_q4lTJ8V-AQ 02:04).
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
-- The companion sets off this long after the entry lines.
local walkStartSeconds = 3
-- 6 yalms a tick walks the trail in about 94 s; the start delay and holds bring it to the retail
-- 1:45-2:00 (4FX3ZhdJHzs, BKZbj5kRgI8).
local leadStep = 6.0
-- Retail lets the player overtake with no failure (OTQHqYuCf1Y 02:31), so a player this far
-- ahead along the trail speeds her up.
local catchUpStep = 9.0
local catchUpMargin = 5.0
-- She holds while the player trails her by more than this along the trail.
local holdDistance = 20.0
-- The along-trail window a player's position projects into, around the companion's cursor.
local projectBehindWindow = 40.0
local projectAheadWindow = 120.0
-- She stops this far short of the scout's post, beside her.
local trailStopShort = 5.0

-- Calibration after Together We Stand: the ring's exit radius, held ten ticks, measured from the
-- trail still ahead of her so a player who overtakes her is never ejected.
local leashDistance = 60.0
local leashTicks = 10

-- The player this close to the scout counts as arrived.
local arrivalRange = 20.0
-- The hounds engage this long after the arrival line, or at once this close to the scout.
local engageDelaySeconds = 10
local engageRange = 12.0
-- Calibration inside the retail 2-15 s between the second kill and man40220 (CzOZbg9oq38 03:15-03:25).
local settleDelaySeconds = 6

-- Sibling-duty calibration: engagement radius and companion leash, the Bowl's values.
local assistRange = 15.0
local assistLeash = 20.0
-- Together We Stand follower calibration.
local companionLeadDistance = 5.0
-- A running player covers 6.8 yalms per 1 s tick.
local runSpeed = 6.8
local runStep = runSpeed * tickSeconds

-- Placement, y on bahamut's zone 151 navmesh; the man40210 insert puts her
-- elsewhere in a cutscene only.
local scoutPost =
{
    classId = bahamut.enpcClass.WOUNDED_REBEL_WARRIOR,
    uniqueId = 'Man402_Wounded_Rebel_Warrior',
    x = 1852.386,
    y = 16.784,
    z = -1707.334,
    rot = -0.302,
}

-- Battle npc ids from the zone's spawn catalog.
local hounds =
{
    bahamut.battleNpcSpawn.EAST_SHROUD.BLOODHOUND_1, -- Bloodhound
    bahamut.battleNpcSpawn.EAST_SHROUD.BLOODHOUND_2, -- Bloodhound
}

local failDuty

function content.onCreate(starterPlayer, contentArea, director)
    local follower = bahamut.trail.new(bahamut.dutyTrails.ofMenTheySing)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,
        companionId = nil,
        companionTarget = nil,
        ringActorId = nil,
        houndIds = {},
        trail = follower,
        trailStopAt = follower.length - trailStopShort,
        trailSeated = false,
        trailFinished = false,
        awayTicks = 0,
        arrivedAt = nil,
        houndsEngaged = false,
        firstKillSaid = false,
        defeatedAt = nil,
        winSignalledAt = nil,
    }
    content:begin(contentArea, state)

    -- A failed run leaves the kill flag behind; CampSceneSeen is kept so a retry skips man40210.
    local definition = Quest.getByQuestId(questId)
    if definition ~= nil then
        definition:setFlag(starterPlayer, 'HoundsDefeated', false)
    end

    -- Content battle NPCs spawn with no behavior flags, so the hounds stand by the scout until sent.
    local mobs = {}
    for _, spawnId in ipairs(hounds) do
        local mob = getWorldManager().spawnBattleNpcById(spawnId, contentArea)
        if mob ~= nil then
            state.houndIds[mob.actorId] = true
            mob:changeState(bahamut.actorState.ACTIVE)
            mobs[#mobs + 1] = mob
        end
    end

    local ring = getWorldManager().spawnBattleNpcById(
        bahamut.battleNpcSpawn.EAST_SHROUD.CONTENT_PRIVATE_AREA_RANGE_2, contentArea)
    state.ringActorId = ring ~= nil and ring.actorId or nil

    local scout = contentArea:spawnActor(scoutPost.classId, scoutPost.uniqueId,
        scoutPost.x, scoutPost.y, scoutPost.z, scoutPost.rot, 0)

    local companion = getWorldManager().spawnBattleNpcById(
        bahamut.battleNpcSpawn.EAST_SHROUD.PATH_COMPANION_2, contentArea,
        starterPlayer:getSNpcActorClassId(), starterPlayer:getSNpcNickname())
    if companion == nil then
        failDuty(state, contentArea, starterPlayer, true)
        return
    end

    companion:changeState(bahamut.actorState.PASSIVE)
    companion:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
    -- The player has no HP lock; a knockout fails the duty.
    state.companionId = companion.actorId
    starterPlayer.currentParty:addMember(companion.actorId)

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(companion)
    if ring ~= nil then
        director:addMember(ring)
    end

    if scout ~= nil then
        director:addMember(scout)
    end

    for i = 1, #mobs do
        director:addMember(mobs[i])
    end

    director:startContentGroup()
end

-- Retail keeps journal 5 through a failure and ejects in place: 50012 then 34110, no journal
-- line (1BlxrjN_vu8 03:05). A knockout leaves the player where they fell.
failDuty = function(state, area, player, eject)
    state.done = true
    content:sendLine(area, bahamut.gameMessage.UNBOUND_FROM_DUTY)
    if eject then
        content:sendLine(area, bahamut.gameMessage.M34_HAVE_LEFT_INSTANCE)
    end

    area:contentFinished()
    if eject then
        -- Before the player's first live tick, the landing is where they stand. The hook player
        -- handle carries its point only through getPos, indexed from 0.
        local x, y, z, rot = bahamut.trail.pointAt(state.trail, 0)
        local pos = player:getPos()
        if pos ~= nil and not (pos[0] == 0 and pos[1] == 0 and pos[2] == 0) then
            x, y, z, rot = pos[0], pos[1], pos[2], pos[3]
        end

        getWorldManager():warpToPublicArea(player, x, y, z, rot)
    end
end

-- Retail shows "<nickname>: <text>" on Say (3U2vXxGMRX8 01:00). The client fills $EB(1) with the
-- forename itself (its man402 script says rows 121, 126 and 129 with no argument), so none is sent.
-- Nine-row packs by personality position; a Miqo'te companion here reads 7 (4FX3ZhdJHzs 04:25).
local function companionSay(area, starterPlayer, companion, base)
    local position = bahamut.companion.packPosition(starterPlayer:getSNpcPersonality())
    area:sendGameMessage(companion.actorId, base + position - 1, bahamut.messageType.SAY)
end

-- The retail entry order after the transfer's own 34108; no objective line.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.TIME_REMAINING, dutyLimitMinutes },
}

local function isAnyHoundEngaged(state, mobs)
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob ~= nil and state.houndIds[mob.actorId] and mob:isEngaged() then
            return true
        end
    end

    return false
end

-- Returns the point she was sent to this tick, or nil when she did not move.
local function runLead(state, companion, owner, elapsed)
    if state.trailFinished or state.entryAt == nil or elapsed - state.entryAt < walkStartSeconds then
        return nil
    end

    -- A per-tick moveTo would undo the engine's chase.
    if state.companionTarget ~= nil or companion:isEngaged() then
        return nil
    end

    local follower = state.trail
    if not state.trailSeated then
        state.trailSeated = true
        follower.cursor = bahamut.trail.project(follower, companion.positionX, companion.positionZ)
    end

    local along = bahamut.trail.project(follower, owner.positionX, owner.positionZ,
        follower.cursor - projectBehindWindow, follower.cursor + projectAheadWindow, follower.cursor)
    if follower.cursor - along > holdDistance then
        return nil
    end

    local step = along > follower.cursor + catchUpMargin and catchUpStep or leadStep
    local x, y, z, rotation, finished = bahamut.trail.advance(follower, step * tickSeconds, state.trailStopAt)
    companion:moveTo(x, y, z, rotation, bahamut.actorState.ACTIVE)
    state.trailFinished = finished
    return { x = x, y = y, z = z }
end

-- The handle keeps last tick's applied position, so a moved companion is read from the commanded point.
local function moveRing(state, area, companion, commanded)
    if state.ringActorId == nil then
        return
    end

    local at = commanded or { x = companion.positionX, y = companion.positionY, z = companion.positionZ }
    local allies = area:getAllies()
    for i = 1, #allies do
        local ally = allies[i]
        if ally ~= nil and ally.actorId == state.ringActorId then
            ally:moveTo(at.x, at.y, at.z, 0.000, bahamut.actorState.ACTIVE)
            return
        end
    end
end

-- Measured from the trail still ahead of her: the remainder of the tick is skipped while away.
local function runLeash(state, area, starterPlayer, owner)
    local follower = state.trail
    local _, offset = bahamut.trail.project(follower, owner.positionX, owner.positionZ, follower.cursor, follower.length)
    local away, expired = content:checkLeash(state, area, offset, leashDistance, leashTicks)
    if expired then
        failDuty(state, area, starterPlayer, true)
    end

    return away
end

local function isNearScout(owner, range)
    return bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, scoutPost.x, scoutPost.z) <= range
end

local function runArrival(state, area, starterPlayer, owner, companion, mobs, elapsed)
    if state.arrivedAt ~= nil then
        return
    end

    if state.trailFinished or isAnyHoundEngaged(state, mobs) or isNearScout(owner, arrivalRange) then
        state.arrivedAt = elapsed
        companionSay(area, starterPlayer, companion, text.MUST_GUARD_HER_OUR_LIVES)
    end
end

-- A content mob never aggroes on its own, so the hounds are sent at the player by hand.
local function runHoundEngage(state, owner, mobs, elapsed)
    if state.houndsEngaged or state.arrivedAt == nil then
        return
    end

    if elapsed - state.arrivedAt < engageDelaySeconds and not isAnyHoundEngaged(state, mobs)
        and not isNearScout(owner, engageRange) then
        return
    end

    state.houndsEngaged = true
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob ~= nil and state.houndIds[mob.actorId] then
            bahamut.ally.engageTarget(mob, owner)
        end
    end
end

-- A defeated roster member drops out of area:getMobs(); the engage gate keeps a pre-apply roster from reading as a win.
local function runKills(state, area, definition, starterPlayer, companion, mobs, elapsed)
    if not state.houndsEngaged then
        return
    end

    local live = 0
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob ~= nil and state.houndIds[mob.actorId] then
            live = live + 1
        end
    end

    if live <= 1 and not state.firstKillSaid then
        state.firstKillSaid = true
        companionSay(area, starterPlayer, companion, text.LOOK_WHAT_WRAPPED_ABOUT_HOUNDS)
    end

    if live == 0 and state.defeatedAt == nil then
        state.defeatedAt = elapsed
        companionSay(area, starterPlayer, companion, text.THATS_RINGS_FASTENED_HOUNDS_THOSE)
        definition:setFlag(starterPlayer, 'HoundsDefeated', true)
    end
end

local function runWin(state, elapsed)
    if state.defeatedAt ~= nil and elapsed - state.defeatedAt >= settleDelaySeconds then
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentMan40201.winSignal, elapsed)
    end
end

local function isLiveHostile(state, mob)
    return state.houndIds[mob.actorId] == true
end

-- She joins the hostile the player attacks, or any hostile engaged near the player.
local assistOptions =
{
    leash = assistLeash,
    range = assistRange,
    ownerTargetFirst = true,
    eligible = function(state, mob, owner)
        return isLiveHostile(state, mob) and (mob:isEngaged() or owner.target == mob.actorId)
    end,
}

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local state = content:runOf(area)
    if not state or state.done then return end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    -- A retail knockout releases the duty; area:getPlayers() skips a dead player.
    if starterPlayer:isDead() then
        failDuty(state, area, starterPlayer, false)
        return
    end

    -- A roster entry carries only positions and the attack target; quest state uses starterPlayer.
    local owner = content:firstPlayer(area)

    if not owner then return end

    local companion = starterPlayer:getActorInInstance(state.companionId)
    if companion == nil or not bahamut.utils.hasLivePosition(companion) or not bahamut.utils.hasLivePosition(owner) then
        -- Pre-apply tick: a content spawn reaches the session on a later tick.
        return
    end

    -- The Prog is 10 for the whole live run; the waiter's exit moves it to 15.
    local definition = Quest.getByQuestId(questId)
    if definition == nil or definition:getProg(starterPlayer) ~= 10 then return end

    if elapsed >= dutyLimitSeconds then
        failDuty(state, area, starterPlayer, true)
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)
    content:sendReminders(state, area, elapsed, reminders)

    local mobs = area:getMobs()
    local commanded = runLead(state, companion, owner, elapsed)
    moveRing(state, area, companion, commanded)
    if runLeash(state, area, starterPlayer, owner) then
        return
    end

    runArrival(state, area, starterPlayer, owner, companion, mobs, elapsed)
    runHoundEngage(state, owner, mobs, elapsed)
    runKills(state, area, definition, starterPlayer, companion, mobs, elapsed)
    runWin(state, elapsed)

    -- After the trail she fights beside the player and follows them. The finishing tick already
    -- moved her to the stop, and the handle still holds last tick's position.
    if state.trailFinished and commanded == nil then
        bahamut.ally.assist(state, companion, owner, mobs, assistOptions)
        if state.companionTarget == nil and not companion:isEngaged() then
            bahamut.ally.follow(companion, owner, companionLeadDistance, runStep)
        end
    end
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state and not state.done then
        failDuty(state, contentArea, player, true)
    end
end

return content
