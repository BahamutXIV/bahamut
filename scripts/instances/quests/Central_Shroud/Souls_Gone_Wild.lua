-----------------------------------
-- Content: SimpleContentMan0g101
-- Quest: Souls Gone Wild phase 65, zone 150
-- Wiki: https://bahamut.miraheze.org/wiki/Souls_Gone_Wild
-- Escort duty: Powle and Sansa march to Miounne's stump while ankle biters ambush the party.
-----------------------------------

local contentName = 'SimpleContentMan0g101'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local text = bahamut.questText.soulsGoneWild

local man0g1QuestActorId = bahamut.actorId.QUEST_MASK + bahamut.quest.mainScenario.SOULS_GONE_WILD
local retryPhase = 60

-- Text 51005 takes Powle's actor id. Text 25018 takes minutes.

local holdRadius = 28.0     -- live biter within this of a kid/player -> hold the march
local engageRadius = 18.0   -- biter pulls onto the player inside this
local leadDistance = 5.0    -- Powle closes to within this of the player
local followGap = 6.0       -- Sansa trails Powle by up to this before stepping
local arrivalRadius = 20.0  -- player inside this of the stump -> arrival
local nearGoalRadius = 40.0 -- player inside this of the stump -> nearGoal dialogue

local tickSeconds = 1.0
local runSpeed = 6.8                     -- yalms per second
local runStep = runSpeed * tickSeconds
local dialogueIntervalSeconds = 20       -- march flavour dialogue rate limit
local kidHurtDialogueCooldownSeconds = 5 -- rate limit for the kid-hit dialogue pair
local escortLimitMinutes = 30
local escortLimitSeconds = escortLimitMinutes * 60

local ringMoveEpsilon = 0.5 -- ring displacement below this is not worth a move or a marker refresh

-- The client reads the minimap circle's position only when the marker is set,
-- so every real ring move is followed by a marker refresh.
local function moveRing(state, ring, x, y, z)
    if ring == nil then
        return
    end

    if state.ringX ~= nil and bahamut.utils.horizontalDistance(state.ringX, state.ringZ, x, z) < ringMoveEpsilon then
        return
    end

    ring:moveTo(x, y, z, 0.000, 2)
    ring:refreshMapMarker()
    state.ringX = x
    state.ringZ = z
end

local arrivalGoal = { x = -756.770, y = 22.770, z = -1092.330 }
local gateEject = { x = -194.730, y = 3.540, z = -1021.330, rot = -1.642 }

local hostiles =
{ -- Ankle Biter x6
    bahamut.battleNpcSpawn.CENTRAL_SHROUD.ANKLE_BITER_1,
    bahamut.battleNpcSpawn.CENTRAL_SHROUD.ANKLE_BITER_2,
    bahamut.battleNpcSpawn.CENTRAL_SHROUD.ANKLE_BITER_3,
    bahamut.battleNpcSpawn.CENTRAL_SHROUD.ANKLE_BITER_4,
    bahamut.battleNpcSpawn.CENTRAL_SHROUD.ANKLE_BITER_5,
    bahamut.battleNpcSpawn.CENTRAL_SHROUD.ANKLE_BITER_6,
}

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,             -- counted ticks; elapsed = tickCount * tickSeconds
        lastDialogueSeconds = nil, -- march flavour dialogue rate limit
        lastKidHurtSeconds = nil,  -- kid-hit dialogue rate limit
        lastNear = 0,              -- contested biter count last tick (wave-outcome action)
        sawKids = false,           -- both kids observed alive at least once (death detection)
        calledNearGoal = false,
        powleHp = nil,             -- HP snapshots for the kid-hit dialogue
        sansaHp = nil,
        mobsLive = {},
        mobsEngaged = {},
        ringActorId = nil, -- minimap-halo ally id (re-acquired from the roster per tick)
        powleId = nil,
        sansaId = nil,
    }
    content:begin(contentArea, state)

    -- Spawn ids 26-34 in one contiguous sweep, in catalog order.
    local spawnIds =
    {
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.POWLE_1,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.SANSA_1,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.ANKLE_BITER_1,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.ANKLE_BITER_2,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.ANKLE_BITER_3,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.ANKLE_BITER_4,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.ANKLE_BITER_5,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.ANKLE_BITER_6,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.CONTENT_PRIVATE_AREA_RANGE_1,
    }
    local npcs = {}
    for i = 1, #spawnIds do
        local id = spawnIds[i]
        npcs[id] = getWorldManager().spawnBattleNpcById(id, contentArea)
    end

    local powle, sansa, ring = npcs[bahamut.battleNpcSpawn.CENTRAL_SHROUD.POWLE_1],
        npcs[bahamut.battleNpcSpawn.CENTRAL_SHROUD.SANSA_1], npcs[bahamut.battleNpcSpawn.CENTRAL_SHROUD.CONTENT_PRIVATE_AREA_RANGE_1]
    state.powleId = powle.actorId
    state.sansaId = sansa.actorId
    state.ringActorId = ring.actorId

    local mobs = {}
    for _, id in ipairs(hostiles) do
        mobs[#mobs + 1] = npcs[id]
    end

    starterPlayer:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(powle)
    director:addMember(sansa)
    director:addMember(ring)
    for i = 1, #mobs do
        director:addMember(mobs[i])
    end
end

-- Dialogue text uses the Man0g1 quest actor through the content-area root.
local function say(area, textId)
    area:sendGameMessage(man0g1QuestActorId, textId, bahamut.messageType.SYSTEM)
end

local function escortFail(state, area, owner)
    area:setQuestPhase(man0g1QuestActorId, retryPhase)
    content:finishRun(state, area, owner, gateEject)
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local owner = content:firstPlayer(area)
    local mobs = area:getMobs()     -- live-only, hostile (the 6 biters)
    local allies = area:getAllies() -- live-only, non-hostile (Powle, Sansa, ring)

    if not owner then return end

    local state = content:runOf(area)
    if not state or state.done then return end

    local worldMasterId = getWorldMaster().actorId

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds
    if elapsed >= escortLimitSeconds then
        escortFail(state, area, owner)
        return
    end

    content:sendReminders(state, area, elapsed)

    local powle, sansa, ring = nil, nil, nil
    for i = 1, #allies do
        local ally = allies[i]
        if ally then
            if state.powleId ~= nil and ally.actorId == state.powleId then
                powle = ally
            elseif state.sansaId ~= nil and ally.actorId == state.sansaId then
                sansa = ally
            elseif state.ringActorId ~= nil and ally.actorId == state.ringActorId then
                ring = ally
            end
        end
    end

    if powle and sansa then
        if not state.sawKids then
            -- Text 51005 resolves Powle's display name from his actor id.
            content:sendLine(area, bahamut.gameMessage.PROTECT_FROM_HARM, powle.actorId)
            content:sendLine(area, bahamut.gameMessage.BOUND_BY_DUTY)
            content:sendLine(area, bahamut.gameMessage.TIME_REMAINING, escortLimitMinutes)
            say(area, text.DUTY_START)
        end

        state.sawKids = true
    elseif state.sawKids then
        escortFail(state, area, owner)
        return
    else
        return
    end

    if not bahamut.utils.hasLivePosition(powle) or not bahamut.utils.hasLivePosition(owner) then
        return
    end

    -- Kid-hit dialogue is rate-limited from HP deltas.
    local powleHp = powle:getHP()
    local sansaHp = sansa and sansa:getHP() or nil
    if (state.powleHp ~= nil and powleHp < state.powleHp)
        or (state.sansaHp ~= nil and sansaHp ~= nil and sansaHp < state.sansaHp) then
        if state.lastKidHurtSeconds == nil or (elapsed - state.lastKidHurtSeconds) >= kidHurtDialogueCooldownSeconds then
            state.lastKidHurtSeconds = elapsed
            say(area, (state.tickCount % 2 == 0) and text.KID_HURT_YELP or text.KID_HURT_GRIPE)
        end
    end

    state.powleHp = powleHp
    state.sansaHp = sansaHp

    -- Nearby live biters engage the player. The children never fight.
    local nearLive = 0
    local anyEngaged = false
    local liveIds = {}
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob and bahamut.utils.hasLivePosition(mob) then
            liveIds[mob.actorId] = true
            local dMob = math.min(
                bahamut.utils.horizontalDistance(mob.positionX, mob.positionZ, powle.positionX, powle.positionZ),
                bahamut.utils.horizontalDistance(mob.positionX, mob.positionZ, owner.positionX, owner.positionZ))
            if dMob <= holdRadius then
                nearLive = nearLive + 1
            end

            if mob:isEngaged() then
                anyEngaged = true
                if not state.mobsEngaged[mob.actorId] then
                    state.mobsEngaged[mob.actorId] = true
                    area:sendGameMessageLocalizedDisplayName(
                        worldMasterId, bahamut.gameMessage.MOB_ENGAGED, bahamut.messageType.SYSTEM, bahamut.displayName.ANKLE_BITER)
                    say(area, text.AMBUSH_CALLOUT)
                end
            end

            if dMob <= engageRadius and not mob:isEngaged() then
                bahamut.ally.engageTarget(mob, owner)
            end
        end
    end

    for id in pairs(state.mobsLive) do
        if not liveIds[id] then
            area:sendGameMessageLocalizedDisplayName(
                worldMasterId, bahamut.gameMessage.MOB_DEFEATED, bahamut.messageType.SYSTEM, bahamut.displayName.ANKLE_BITER)
        end
    end

    state.mobsLive = liveIds

    moveRing(state, ring, powle.positionX, powle.positionY, powle.positionZ)

    if nearLive == 0 and state.lastNear > 0 then
        say(area, text.WAVE_CLEAR)
        say(area, text.MARCH_RESUME)
    end

    state.lastNear = nearLive

    if nearLive > 0 or anyEngaged then
        return
    end

    if bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, arrivalGoal.x, arrivalGoal.z) <= arrivalRadius then
        state.done = true
        say(area, text.ARRIVAL_THANKS)
        say(area, text.STUMP_IN_SIGHT)
        sendSignal('escortComplete')
        return
    end

    -- Powle follows the player's live ground position at run speed.
    local dPlayer = bahamut.utils.horizontalDistance(powle.positionX, powle.positionZ, owner.positionX, owner.positionZ)
    if dPlayer > leadDistance then
        local d = math.max(dPlayer, 0.001)
        local dx = (owner.positionX - powle.positionX) / d
        local dz = (owner.positionZ - powle.positionZ) / d
        local step = math.min(runStep, dPlayer)
        local nextX, nextZ = powle.positionX + dx * step, powle.positionZ + dz * step
        powle:moveTo(nextX, owner.positionY, nextZ, math.atan2(dx, dz), 2)
        moveRing(state, ring, nextX, owner.positionY, nextZ)
    end

    if not state.calledNearGoal
        and bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, arrivalGoal.x, arrivalGoal.z) <= nearGoalRadius then
        state.calledNearGoal = true
        say(area, text.NEAR_GOAL)
    end

    -- Sansa follows Powle and never fights.
    if sansa ~= nil and bahamut.utils.hasLivePosition(sansa) then
        local dGap = bahamut.utils.horizontalDistance(sansa.positionX, sansa.positionZ, powle.positionX, powle.positionZ)
        if dGap > followGap then
            local d = math.max(dGap, 0.001)
            local dx = (powle.positionX - sansa.positionX) / d
            local dz = (powle.positionZ - sansa.positionZ) / d
            local step = math.min(runStep, dGap - followGap * 0.5)
            sansa:moveTo(sansa.positionX + dx * step, powle.positionY, sansa.positionZ + dz * step,
                math.atan2(dx, dz), 2)
        end
    end

    if state.lastDialogueSeconds == nil or (elapsed - state.lastDialogueSeconds) >= dialogueIntervalSeconds then
        state.lastDialogueSeconds = elapsed
        say(area, (state.tickCount % 3 == 0) and text.WAVE_THANKS or text.TRIP_ENJOYMENT)
    end
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state == nil then
        return
    end

    if state.done then
        return
    end

    escortFail(state, contentArea, player)
end

return content
