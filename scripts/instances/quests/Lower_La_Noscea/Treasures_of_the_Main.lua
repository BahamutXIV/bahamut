-----------------------------------
-- Content: SimpleContentMan0l101
-- Quest: Treasures of the Main phase 50, zone 128
-- Wiki: https://bahamut.miraheze.org/wiki/Treasures_of_the_Main
-- Escort duty: Sisipu walks the trail to Oschon's Torch while ankle biters ambush the party.
-----------------------------------

local contentName = 'SimpleContentMan0l101'
local content = Instance:new({ name = contentName })

local text = bahamut.questText.treasuresOfTheMain

local man0l1QuestActorId = bahamut.actorId.QUEST_MASK + bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN
local retryPhase = 48
local publicEject = { x = -63.250, y = 33.150, z = 164.510, rot = 0.800 }

-- Text 51005 takes Sisipu's actor id. Text 25018 takes minutes.

local holdRadius = 28.0    -- live mob within this of Sisipu/player -> hold the walk
local engageRadius = 18.0  -- mob pulls onto the party inside this
local playerLeash = 15.0   -- Sisipu > this from the player -> she holds and chides
local waypointRadius = 4.0 -- close enough to the lead breadcrumb -> stop stepping
local arrivalRadius = 20.0 -- player inside this of the goal -> arrival
local leadDistance = 5.0   -- how far ahead Sisipu paces in the follow fallback
local moveEpsilon = 0.3    -- player displacement/tick above this = "walking"

local tickSeconds = 1.0
local runSpeed = 6.8               -- yalms per second
local runStep = runSpeed * tickSeconds
local dialogueIntervalSeconds = 20 -- dawdle/guidance rate limit
local escortLimitMinutes = 30
local escortLimitSeconds = escortLimitMinutes * 60

local hurtHpRatio = 0.5         -- at/below -> sisipuHurt
local closeHpRatio = 0.85       -- at/below -> waveClose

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

local arrivalGoal = { x = 137.440, y = 60.330, z = 1322.000 }
content.ARRIVAL_GOAL = arrivalGoal

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        wpIndex = 1,               -- next trail breadcrumb (re-seated to nearest on first walk tick)
        tickCount = 0,             -- counted ticks; elapsed = tickCount * tickSeconds
        lastDialogueSeconds = nil, -- shared dawdle/guidance rate limit
        lastNear = 0,              -- contested mob count last tick (wave-outcome action)
        sawEscort = false,        -- Sisipu observed alive at least once (death detection)
        waveEscortFought = false, -- Sisipu engaged this wave (thank-you variant)
        trailInit = false,
        mobsLive = {},
        mobsEngaged = {},
        ringActorId = nil, -- minimap-halo ally id (re-acquired from the roster per tick)
        lastOwnerX = nil,
        lastOwnerZ = nil,
    }
    content:begin(contentArea, state)

    local sisipu = getWorldManager().spawnBattleNpcById(bahamut.battleNpcSpawn.LOWER_LA_NOSCEA.SISIPU_1, contentArea)
    local mobs = {}
    for bnpcId = bahamut.battleNpcSpawn.LOWER_LA_NOSCEA.ANKLE_BITER_1, bahamut.battleNpcSpawn.LOWER_LA_NOSCEA.ANKLE_BITER_8 do
        table.insert(mobs, getWorldManager().spawnBattleNpcById(bnpcId, contentArea))
    end

    local ring = getWorldManager().spawnBattleNpcById(bahamut.battleNpcSpawn.LOWER_LA_NOSCEA.CONTENT_PRIVATE_AREA_RANGE_1, contentArea)
    state.ringActorId = ring.actorId


    starterPlayer:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(sisipu)
    director:addMember(ring)
    for i = 1, #mobs do
        director:addMember(mobs[i])
    end
end

-- Dialogue text uses the Man0l1 quest actor through the content-area root.
local function say(area, textId)
    if textId == nil then
        return
    end

    area:sendGameMessage(man0l1QuestActorId, textId, bahamut.messageType.SYSTEM)
end

local function escortFail(state, area, owner)
    area:setQuestPhase(man0l1QuestActorId, retryPhase)
    content:finishRun(state, area, owner, publicEject)
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local owner = content:firstPlayer(area)
    local mobs = area:getMobs()     -- live-only, hostile (the 8 biters)
    local allies = area:getAllies() -- live-only, non-hostile (Sisipu + ring)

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

    local escort = nil
    local ring = nil
    for i = 1, #allies do
        local ally = allies[i]
        if ally then
            if state.ringActorId ~= nil and ally.actorId == state.ringActorId then
                ring = ally
            else
                escort = escort or ally
            end
        end
    end

    if escort then
        if not state.sawEscort then
            -- Text 51005 resolves Sisipu's display name from her actor id.
            content:sendLine(area, bahamut.gameMessage.PROTECT_FROM_HARM, escort.actorId)
            content:sendLine(area, bahamut.gameMessage.BOUND_BY_DUTY)
            content:sendLine(area, bahamut.gameMessage.TIME_REMAINING, escortLimitMinutes)
            say(area, text.DUTY_START)
        end

        state.sawEscort = true
    elseif state.sawEscort then
        escortFail(state, area, owner)
        return
    else
        return
    end

    if not bahamut.utils.hasLivePosition(escort) or not bahamut.utils.hasLivePosition(owner) then
        return
    end

    local nearLive = 0
    local anyEngaged = false
    local nearestMob, nearestD = nil, math.huge
    local liveIds = {}
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob and bahamut.utils.hasLivePosition(mob) then
            liveIds[mob.actorId] = true
            local dMob = math.min(
                bahamut.utils.horizontalDistance(mob.positionX, mob.positionZ, escort.positionX, escort.positionZ),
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
                end
            end

            if dMob < nearestD then
                nearestMob, nearestD = mob, dMob
            end

            if dMob <= engageRadius and not mob:isEngaged() then
                bahamut.ally.engageTarget(mob, (i % 2 == 0) and escort or owner)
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

    moveRing(state, ring, escort.positionX, escort.positionY, escort.positionZ)

    if not escort:isEngaged() and nearestMob ~= nil and nearestD <= engageRadius then
        bahamut.ally.engageTarget(escort, nearestMob)
    end

    if escort:isEngaged() then
        state.waveEscortFought = true
    end

    if nearLive == 0 and state.lastNear > 0 then
        local hp, maxHp = escort:getHP(), escort:getMaxHP()
        local ratio = (maxHp > 0) and (hp / maxHp) or 1.0
        if ratio <= hurtHpRatio then
            say(area, text.SISIPU_HURT)
        elseif ratio <= closeHpRatio then
            say(area, text.WAVE_CLOSE)
        elseif state.waveEscortFought then
            say(area, text.WAVE_THANKS)
        else
            say(area, text.WAVE_CLEAN)
        end

        state.waveEscortFought = false
    end

    state.lastNear = nearLive

    if nearLive > 0 or anyEngaged or escort:isEngaged() then
        return
    end

    if bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, arrivalGoal.x, arrivalGoal.z) <= arrivalRadius then
        state.done = true
        say(area, text.ARRIVAL)
        sendSignal('escortComplete')
        return
    end

    local dPlayer = bahamut.utils.horizontalDistance(escort.positionX, escort.positionZ, owner.positionX, owner.positionZ)
    local trail = bahamut.dutyTrails.treasuresOfTheMain
    if not state.trailInit then
        state.trailInit = true
        local bestI, bestD = 1, math.huge
        for i = 1, #trail do
            local d = bahamut.utils.horizontalDistance(escort.positionX, escort.positionZ, trail[i].x, trail[i].z)
            if d < bestD then bestI, bestD = i, d end
        end

        state.wpIndex = bestI
    end

    if dPlayer > playerLeash then
        if state.lastDialogueSeconds == nil or (elapsed - state.lastDialogueSeconds) >= dialogueIntervalSeconds then
            state.lastDialogueSeconds = elapsed
            say(area, text.DAWDLE)
        end

        return
    end

    if state.wpIndex <= #trail then
        local wp, d
        repeat
            wp = trail[state.wpIndex]
            d = wp and bahamut.utils.horizontalDistance(escort.positionX, escort.positionZ, wp.x, wp.z) or nil
            if d ~= nil and d <= waypointRadius then
                state.wpIndex = state.wpIndex + 1
            end
        until wp == nil or d == nil or d > waypointRadius or state.wpIndex > #trail
        if wp ~= nil and d ~= nil and d > waypointRadius then
            local dx = (wp.x - escort.positionX) / d
            local dz = (wp.z - escort.positionZ) / d
            local step = math.min(runStep, d)
            local nextX, nextZ = escort.positionX + dx * step, escort.positionZ + dz * step
            escort:moveTo(nextX, wp.y, nextZ, math.atan2(dx, dz), 2)
            moveRing(state, ring, nextX, wp.y, nextZ)
        end
    else
        local moved = (state.lastOwnerX ~= nil)
            and bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, state.lastOwnerX, state.lastOwnerZ)
            or 0
        if dPlayer > leadDistance and moved > moveEpsilon then
            local d = math.max(dPlayer, 0.001)
            local dx = (owner.positionX - escort.positionX) / d
            local dz = (owner.positionZ - escort.positionZ) / d
            local step = math.min(runStep, dPlayer)
            local nextX, nextZ = escort.positionX + dx * step, escort.positionZ + dz * step
            escort:moveTo(nextX, owner.positionY, nextZ, math.atan2(dx, dz), 2)
            moveRing(state, ring, nextX, owner.positionY, nextZ)
        end
    end

    state.lastOwnerX = owner.positionX
    state.lastOwnerZ = owner.positionZ

    if state.lastDialogueSeconds == nil or (elapsed - state.lastDialogueSeconds) >= dialogueIntervalSeconds then
        state.lastDialogueSeconds = elapsed
        say(area, text.GUIDANCE)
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
