-----------------------------------
-- Content: SimpleContentMan0u102
-- Quest: Court in the Sands phase 65, zone 170
-- Wiki: https://bahamut.miraheze.org/wiki/Court_in_the_Sands
-- Escort duty: F'lhaminn walks from the Gate of Nald to Camp Black Brush while chinchillas ambush the party.
-----------------------------------

local contentName = 'SimpleContentMan0u102'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local text = bahamut.questText.courtInTheSands

local man0u1QuestActorId = bahamut.actorId.QUEST_MASK + bahamut.quest.mainScenario.COURT_IN_THE_SANDS

-- The pool-backed ring stays in getAllies() for the minimap halo.

local tickSeconds = 1.0

local holdRadius = 28.0
local engageRadius = 18.0
local leadDistance = 5.0
local arrivalRadius = 20.0
local nearGoalRadius = 60.0
-- Uncontested ticks at the arrival goal before the hold gate releases
-- anyway, so an unreachable straggler chinchilla can't block it forever.
local arrivalGraceTicks = 10 / tickSeconds

local runSpeed = 6.8 -- yalms per second
local runStep = runSpeed * tickSeconds
local escortLimitMinutes = 30
local escortLimitSeconds = escortLimitMinutes * 60

-- Gate of Nald warp-in / eject point (matches the quest script's own
-- changeZoneContent/warpToPublicArea coordinates for this duty).
local warpIn = { x = -34.500, y = 183.000, z = -68.900, rot = -3.000 }
local gateEject = { x = warpIn.x, y = warpIn.y, z = warpIn.z, rot = warpIn.rot }
-- Camp Black Brush arrival goal (matches 02_Court_in_the_Sands.lua's
-- post-arrival changeZone destination).
local arrivalGoal = { x = 34.800, y = 201.000, z = -480.500 }

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,
        lastNear = 0,
        sawEscortee = false,
        saidSoClose = false,
        mobsLive = {},
        mobsEngaged = {},
        ringActorId = nil,
        flhaminnId = nil,
        arrivalHoldTicks = 0,
    }
    content:begin(contentArea, state)

    local flhaminn = getWorldManager().spawnBattleNpcById(bahamut.battleNpcSpawn.CENTRAL_THANALAN.FLHAMINN_1, contentArea)
    state.flhaminnId = flhaminn.actorId

    local mobs = {}
    for bnpcId = bahamut.battleNpcSpawn.CENTRAL_THANALAN.CHINCHILLA_1, bahamut.battleNpcSpawn.CENTRAL_THANALAN.CHINCHILLA_8 do
        table.insert(mobs, getWorldManager().spawnBattleNpcById(bnpcId, contentArea))
    end

    local ring = getWorldManager().spawnBattleNpcById(bahamut.battleNpcSpawn.CENTRAL_THANALAN.CONTENT_PRIVATE_AREA_RANGE_1, contentArea)
    state.ringActorId = ring.actorId

    -- F'lhaminn stays passive to avoid the weaponless-model T-pose; chinchillas are hostile.
    flhaminn:changeState(0)
    for i = 1, #mobs do
        mobs[i]:changeState(2)
    end

    -- The player keeps the 1-HP floor; F'lhaminn takes real damage and can fail the duty.
    starterPlayer:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(flhaminn)
    director:addMember(ring)
    for i = 1, #mobs do
        director:addMember(mobs[i])
    end
end

local function sayFlhaminn(area, sayId)
    area:sendGameMessage(man0u1QuestActorId, sayId, bahamut.messageType.SYSTEM)
end

-- Failure sends no success signal; contentFinished clears the stale park for retry.
local function escortFail(state, area, owner)
    sayFlhaminn(area, text.IM_HURT)
    sayFlhaminn(area, text.RETREAT)
    content:finishRun(state, area, owner, gateEject)
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local owner = content:firstPlayer(area)
    local mobs = area:getMobs()     -- live-only, hostile (the 8 chinchillas)
    local allies = area:getAllies() -- live-only, non-hostile (F'lhaminn + ring)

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

    local flhaminn, ring = nil, nil
    for i = 1, #allies do
        local ally = allies[i]
        if ally then
            if state.flhaminnId ~= nil and ally.actorId == state.flhaminnId then
                flhaminn = ally
            elseif state.ringActorId ~= nil and ally.actorId == state.ringActorId then
                ring = ally
            end
        end
    end

    if flhaminn then
        if not state.sawEscortee then
            -- Retail entry order: protect -> bound-by-duty -> timer -> opener.
            content:sendLine(area, bahamut.gameMessage.PROTECT_FROM_HARM, flhaminn.actorId)
            content:sendLine(area, bahamut.gameMessage.BOUND_BY_DUTY)
            content:sendLine(area, bahamut.gameMessage.TIME_REMAINING, escortLimitMinutes)
            sayFlhaminn(area, text.DANGERS_AHEAD)
        end

        state.sawEscortee = true
    elseif state.sawEscortee then
        escortFail(state, area, owner)
        return
    else
        return
    end

    if not bahamut.utils.hasLivePosition(flhaminn) or not bahamut.utils.hasLivePosition(owner) then
        return
    end

    -- Ambushes pull onto the player inside engageRadius; only the player fights.
    local nearLive = 0
    local anyEngaged = false
    local liveIds = {}
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob and bahamut.utils.hasLivePosition(mob) then
            liveIds[mob.actorId] = true
            local dMob = math.min(
                bahamut.utils.horizontalDistance(mob.positionX, mob.positionZ, flhaminn.positionX, flhaminn.positionZ),
                bahamut.utils.horizontalDistance(mob.positionX, mob.positionZ, owner.positionX, owner.positionZ))
            if dMob <= holdRadius then
                nearLive = nearLive + 1
            end

            if mob:isEngaged() then
                anyEngaged = true
                if not state.mobsEngaged[mob.actorId] then
                    state.mobsEngaged[mob.actorId] = true
                    area:sendGameMessageLocalizedDisplayName(
                        worldMasterId, bahamut.gameMessage.MOB_ENGAGED, bahamut.messageType.SYSTEM, bahamut.displayName.CHINCHILLA)
                    sayFlhaminn(area, text.NOT_TOO_STRONG)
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
                worldMasterId, bahamut.gameMessage.MOB_DEFEATED, bahamut.messageType.SYSTEM, bahamut.displayName.CHINCHILLA)
        end
    end

    state.mobsLive = liveIds

    if ring ~= nil then
        ring:moveTo(flhaminn.positionX, flhaminn.positionY, flhaminn.positionZ, 0.000, 2)
    end

    if nearLive == 0 and state.lastNear > 0 then
        sayFlhaminn(area, (state.tickCount % 2 == 0) and text.WELL_DONE or text.ARE_YOU_HURT)
        sayFlhaminn(area, text.AMAZING)
    end

    state.lastNear = nearLive

    -- Count grace at the goal even while engaged so a stale straggler cannot block completion.
    local atGoal = bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, arrivalGoal.x, arrivalGoal.z) <= arrivalRadius
    if atGoal then
        state.arrivalHoldTicks = state.arrivalHoldTicks + 1
    else
        state.arrivalHoldTicks = 0
    end

    if (nearLive > 0 or anyEngaged) and state.arrivalHoldTicks < arrivalGraceTicks then
        return
    end

    if atGoal then
        state.done = true
        sayFlhaminn(area, text.JUST_AHEAD)
        -- Sent only on arrival: quest resume treats any resume as success.
        sendSignal('man0u1EscortComplete')
        return
    end

    local dPlayer = bahamut.utils.horizontalDistance(flhaminn.positionX, flhaminn.positionZ, owner.positionX, owner.positionZ)
    if dPlayer > leadDistance then
        local d = math.max(dPlayer, 0.001)
        local dx = (owner.positionX - flhaminn.positionX) / d
        local dz = (owner.positionZ - flhaminn.positionZ) / d
        local step = math.min(runStep, dPlayer)
        flhaminn:moveTo(flhaminn.positionX + dx * step, owner.positionY, flhaminn.positionZ + dz * step,
            math.atan2(dx, dz), 2)
    end

    if not state.saidSoClose
        and bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, arrivalGoal.x, arrivalGoal.z) <= nearGoalRadius then
        state.saidSoClose = true
        sayFlhaminn(area, text.SO_CLOSE)
    end
end

-- Leave-duty confirmation uses the same eject-and-retry path.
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
