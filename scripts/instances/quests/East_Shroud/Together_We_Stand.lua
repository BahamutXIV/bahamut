-----------------------------------
-- Content: SimpleContentMan20601
-- Quest: Together We Stand phase 20, zone 151
-- Wiki: https://bahamut.miraheze.org/wiki/Together_We_Stand
-- Escort the Path companion through Moonspore Grove, carry a podling to Flaxio,
-- and leave without alerting the imperial sentries.
-----------------------------------

local contentName = 'SimpleContentMan20601'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local text = bahamut.questText.togetherWeStand
local questId = bahamut.quest.mainScenario.TOGETHER_WE_STAND
local man206QuestActorId = bahamut.actorId.QUEST_MASK + questId

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
-- A fail rolls the journal back to the camp trigger with the Prog left at 20.
local retryPhase = 15

-- Detection is script-driven: TickMobAt's passive sight pass skips content battle NPCs, and
-- ApplyLuaContentAreaSpawnBattleNpc sets no behavior flags, so mob_pools.aggro_type never applies.
-- Calibration, the sibling's two values: the range is horizontal only, so a
-- sentry below a player on the grove's slopes still sees them.
local sightRange = 10.0
local concealedSightRange = 3.0
-- An engaged sentry calls the halt once it has closed this far.
local haltRange = 4.0
-- The companion warns of a sentry this far off.
local noticeRange = 25.0
-- A sentry whose quarry is this far from its own post gives up.
local leashRange = 40.0
-- A sentry within this of its post counts as home again.
local homeArrivalRange = 2.0
-- 25 to 30 s between the gain and wear-off lines (22sY4TXGFKM 00:06:34-00:06:59, ytFLMyEg7y0 00:06:19-00:06:49).
local concealSeconds = 30
local companionLeadDistance = 5.0
local runSpeed = 6.8
local runStep = runSpeed * tickSeconds
-- The escort ring's exit radius (actor_class 1290003), so the drawn boundary and the fail rule agree.
local companionFailDistance = 60.0
local companionFailTicks = 10
-- Calibration, both inside the fail distance: the companion joins a sentry engaged this close to the
-- player and breaks off once the player is farther than the leash from it.
local assistRange = 15.0
local assistLeash = 20.0
-- The combatEngaged mirror lags a release by a tick or more, so a sentry released this recently is not applied.
local releaseMirrorLagTicks = 2
local openingLineSeconds = 5

-- The heartbeat is 1 s and a running player covers 6.8 yalms in one tick, so a
-- smaller circle around an owner-recorded point can be stepped over.
local groveSceneRadius = 8.0
local handoffRange = groveSceneRadius
local groveScenePoint = { x = 1927.550, z = -1058.200 }

local landing = { x = 1882.422, y = 34.153, z = -1018.115, rot = 1.392 }
local publicEject = { x = landing.x, y = landing.y, z = landing.z, rot = landing.rot }

-- Nine personality packs, one line per position: the opening line is
-- 542 + p - 1 and the stealth warning 560 + p - 1. 546 and 567 carry no enum
-- pin, so both packs are addressed from their base id.
local personalityPackSize = 9
local companionOpeningTextBase = 542
local companionNoticeTextBase = 560
-- The standing objective is a formatted item reference rather than plain
-- English, so it has no enum constant; its parameters are the podling and 0.
local objectiveMessageId = 51004
-- The content transfer already sent "You have entered an instance." (34108).
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { objectiveMessageId,                 bahamut.item.PODLING, 0 },
    { bahamut.gameMessage.TIME_REMAINING, dutyLimitMinutes },
}

-- Battle npc ids from the zone's spawn catalog, each carrying the home point its
-- spawn row authors. Northbound wave first. The point lives here because the
-- handle spawnBattleNpcById hands back exposes no position
-- (ResolveGeneratedContent in lua_content_bindings.cpp), so there is
-- nothing to read a position off at onCreate.
local imperials =
{
    { id = bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_RETIARIUS_1,  x = 2045.685, y = 32.202, z = -1066.061, rot = -2.886 },
    { id = bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_RETIARIUS_2,  x = 2197.018, y = 31.981, z = -1276.283, rot = -1.602 },
    { id = bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_TRIARIUS_1,   x = 2180.387, y = 40.930, z = -1417.888, rot = -1.169 },
    { id = bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_TRIARIUS_2,   x = 2154.995, y = 49.733, z = -1589.024, rot = 1.203 },
    { id = bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_HASTATUS_1,   x = 2159.232, y = 49.156, z = -1477.923, rot = 2.284 },
    { id = bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_SPECULATOR_1, x = 2032.731, y = 39.953, z = -1099.115, rot = -0.486 },
    { id = bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_RETIARIUS_3,  x = 2135.319, y = 31.936, z = -1084.873, rot = -1.318 },
}

-- Sylph stations: content actors, no mob rows, that answer talks through the quest's prog-20
-- section (Almxio's talk window, d6EBh9gFSVY 00:05:22). The points other than Zoxio's are owner-recorded.
local sylphStations =
{
    -- Open ground beside the escort route's stop. The recorded point sat inside a bush.
    { classId = bahamut.enpcClass.ZOXIO,   uniqueId = 'Zoxio',   x = 2180.000, y = 31.500, z = -1354.000, rot = -0.831 },
    { classId = bahamut.enpcClass.ALMXIO,  uniqueId = 'Almxio',  x = 1997.537, y = 34.554, z = -1070.002, rot = -2.256 },
    { classId = bahamut.enpcClass.DILUXIO, uniqueId = 'Diluxio', x = 2133.905, y = 48.251, z = -1531.625, rot = 2.374 },
    { classId = bahamut.enpcClass.DOKIXIA, uniqueId = 'Dokixia', x = 2239.857, y = 32.004, z = -1697.957, rot = -0.059 },
    { classId = bahamut.enpcClass.FLAXIO,  uniqueId = 'Flaxio',  x = 1979.560, y = 33.426, z = -1067.752, rot = 1.931 },
}

local stationsByUniqueId = {}
for _, station in ipairs(sylphStations) do
    stationsByUniqueId[station.uniqueId] = station
end

local groveFail

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,
        companionId = nil,
        companionTarget = nil,
        ringActorId = nil,
        soldierHome = {},
        engaged = {},
        halted = {},
        homing = {},
        releasedTick = {},
        concealedUntil = nil,
        -- nil until the request counter is read once, so a request left behind
        -- by an earlier run is taken as the baseline and not answered.
        lastConcealRequest = nil,
        openingSaid = false,
        noticeSaid = false,
        awayTicks = 0,
        carryConcealed = false,
        groveConcealed = false,
        groveSignalledAt = nil,
        pickupSignalledAt = nil,
        deliverySignalledAt = nil,
    }
    content:begin(contentArea, state)

    local soldiers = {}
    for _, spawn in ipairs(imperials) do
        local mob = getWorldManager().spawnBattleNpcById(spawn.id, contentArea)
        if mob ~= nil then
            state.soldierHome[mob.actorId] = spawn
            mob:changeState(bahamut.actorState.ACTIVE)
            soldiers[#soldiers + 1] = mob
        end
    end

    local ring = getWorldManager().spawnBattleNpcById(
        bahamut.battleNpcSpawn.EAST_SHROUD.CONTENT_PRIVATE_AREA_RANGE_1, contentArea)
    state.ringActorId = ring ~= nil and ring.actorId or nil

    -- spawnActor hands back an empty handle once the spawn ordinal would leave
    -- the content-actor band (CallGeneratedContentAreaArms in lua_content_bindings.cpp).
    local stations = {}
    for _, station in ipairs(sylphStations) do
        local handle = contentArea:spawnActor(station.classId, station.uniqueId,
            station.x, station.y, station.z, station.rot, 0)
        if handle ~= nil then
            stations[#stations + 1] = handle
        end
    end

    local companion = getWorldManager().spawnBattleNpcById(
        bahamut.battleNpcSpawn.EAST_SHROUD.PATH_COMPANION_1, contentArea,
        starterPlayer:getSNpcActorClassId(), starterPlayer:getSNpcNickname())
    if companion == nil then
        groveFail(state, contentArea, starterPlayer)
        return
    end

    companion:changeState(bahamut.actorState.PASSIVE)
    companion:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
    state.companionId = companion.actorId

    -- The player cannot fall in this engine; the floor keeps a spotted player
    -- standing while they break away.
    starterPlayer:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
    starterPlayer.currentParty:addMember(companion.actorId)

    -- The carry, the grove scene and the concealment request are character
    -- state that outlives a failed run, so a retry must not inherit them. A reloaded
    -- quest tree can leave the definition unregistered for a tick, and the flag
    -- reads then fall back to their zero values.
    local definition = Quest.getByQuestId(questId)
    if definition ~= nil then
        definition:setFlag(starterPlayer, 'CarryingPodling', false)
        definition:setFlag(starterPlayer, 'GroveSceneSeen', false)
        definition:setCharVar(starterPlayer, 'ConcealRequest', 0)
    end

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(companion)
    if ring ~= nil then
        director:addMember(ring)
    end

    for i = 1, #stations do
        director:addMember(stations[i])
    end

    for i = 1, #soldiers do
        director:addMember(soldiers[i])
    end

    director:startContentGroup()
end

-- System lines the quest actor owns. A sentry or the companion sends its own instead.
local function say(area, actorId, textId)
    area:sendGameMessage(actorId, textId, bahamut.messageType.SYSTEM)
end

local function companionLine(starterPlayer, base)
    local personality = bahamut.utils.clamp(starterPlayer:getSNpcPersonality() or 1, 1, personalityPackSize)
    return base + personality - 1
end

-- Failure re-arms the camp trigger and keeps Prog where entry left it.
groveFail = function(state, area, owner)
    state.done = true
    local keyItems = owner:getItemPackage(bahamut.inventoryLocation.KEYITEMS)
    if keyItems:hasItem(bahamut.item.PODLING) then
        keyItems:removeItem(bahamut.item.PODLING, 1)
    end

    if owner.statusEffects.hasStatusEffect(bahamut.statusEffect.INTACT_PODLING_TOTING) then
        owner.statusEffects.removeStatusEffect(bahamut.statusEffect.INTACT_PODLING_TOTING)
    end

    local definition = Quest.getByQuestId(questId)
    if definition ~= nil then
        definition:setFlag(owner, 'CarryingPodling', false)
    end

    -- The phase write comes before the unbind line, the pinned order.
    area:setQuestPhase(man206QuestActorId, retryPhase)
    content:finishRun(state, area, owner, publicEject)
end

-- Concealment is run state, not a status: the client has no row or icon for it. Each ConcealRequest
-- bump casts a fresh aura, and the true return on the tick one takes hold breaks a sentry's pursuit.
local function runConcealment(state, area, starterPlayer, elapsed)
    local definition = Quest.getByQuestId(questId)
    if definition ~= nil then
        local request = definition:getCharVar(starterPlayer, 'ConcealRequest') or 0
        if state.lastConcealRequest == nil then
            state.lastConcealRequest = request
        elseif request ~= state.lastConcealRequest then
            state.lastConcealRequest = request
            state.concealedUntil = elapsed + concealSeconds
            say(area, man206QuestActorId, text.SYLPHS_MAGICKS_ALLOW_BLEND_INTO)
            return true
        end
    end

    if state.concealedUntil ~= nil and elapsed >= state.concealedUntil then
        state.concealedUntil = nil
        say(area, man206QuestActorId, text.SYLPHS_MAGICKS_HAVE_WORN_OFF)
    end

    return false
end

local function isRecentlyReleased(state, actorId)
    local releasedAt = state.releasedTick[actorId]
    return releasedAt ~= nil and state.tickCount - releasedAt <= releaseMirrorLagTicks
end

-- Detection, concealment and the halt line for the seven sentries.
-- Text 536 is never sent: no capture attributes it to this duty.
local function runDetection(state, area, owner, mobs, concealed, lostQuarry)
    local range = concealed and concealedSightRange or sightRange
    local nearUnengaged = false
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob ~= nil and bahamut.utils.hasLivePosition(mob) then
            local home = state.soldierHome[mob.actorId]
            if state.engaged[mob.actorId] then
                local quarryFromPost = home ~= nil
                    and bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, home.x, home.z)
                    or 0.0
                if lostQuarry or quarryFromPost > leashRange then
                    -- enmity.Reset() alone drops the state machine to Idle on the
                    -- next update (MobStateMachine::Update in mob_state_machine.cpp).
                    mob:clearEnmity()
                    state.engaged[mob.actorId] = nil
                    state.halted[mob.actorId] = nil
                    state.homing[mob.actorId] = true
                    state.releasedTick[mob.actorId] = state.tickCount
                elseif not state.halted[mob.actorId]
                    and bahamut.utils.horizontalDistance(mob.positionX, mob.positionZ, owner.positionX, owner.positionZ) <= haltRange then
                    state.halted[mob.actorId] = true
                    say(area, mob.actorId, text.HALT)
                end
            elseif state.homing[mob.actorId] then
                -- Nothing walks a released sentry back, so it is sent one tick
                -- after the release if it is still away from its post.
                state.homing[mob.actorId] = nil
                state.releasedTick[mob.actorId] = state.tickCount
                if home ~= nil
                    and bahamut.utils.horizontalDistance(mob.positionX, mob.positionZ, home.x, home.z) > homeArrivalRange then
                    mob:moveTo(home.x, home.y, home.z, home.rot, bahamut.actorState.ACTIVE)
                end
            elseif mob:isEngaged() and not isRecentlyReleased(state, mob.actorId) then
                -- The engine engaged it, as when the player strikes it from outside sight range.
                state.engaged[mob.actorId] = true
            else
                local dx = owner.positionX - mob.positionX
                local dz = owner.positionZ - mob.positionZ
                local distance = math.sqrt(dx * dx + dz * dz)
                if distance <= noticeRange then
                    nearUnengaged = true
                end

                -- The engine's own sight test: forward half-plane, no half-angle
                -- threshold (findPassiveTarget in mob_detection.cpp).
                local facingX = math.sin(mob.rotation)
                local facingZ = math.cos(mob.rotation)
                if distance <= range and (dx * facingX + dz * facingZ) >= 0.0 then
                    state.engaged[mob.actorId] = true
                    say(area, mob.actorId, text.ENEMIES_SIGHTED)
                    bahamut.ally.engageTarget(mob, owner)
                end
            end
        end
    end

    return nearUnengaged
end

-- She joins only a sentry the duty has engaged, including fights started by the engine.
local assistOptions =
{
    leash = assistLeash,
    range = assistRange,
    eligible = function(state, mob)
        return state.engaged[mob.actorId]
    end,
}

local function isNearStation(owner, station)
    return bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, station.x, station.z) <= handoffRange
end

-- Hand-overs are proximity-raised at Prog 20; the grove trigger is uncaptured.
-- Dokixia and Flaxio show a walk-up, fade and scene with no prompt
-- (d6EBh9gFSVY 00:09:13-00:09:28 and 00:13:48-00:13:58; xMdzV871sSc 00:11:14-00:11:23 and 00:11:37).
local function runSignals(state, area, starterPlayer, owner, elapsed)
    local definition = Quest.getByQuestId(questId)
    if definition == nil or definition:getProg(starterPlayer) ~= 20 then
        return
    end

    local carrying = definition:getFlag(starterPlayer, 'CarryingPodling')
    local groveSeen = definition:getFlag(starterPlayer, 'GroveSceneSeen')

    if groveSeen and not state.groveConcealed then
        state.groveConcealed = true
        state.concealedUntil = elapsed + concealSeconds
        say(area, man206QuestActorId, text.SYLPHS_MAGICKS_ALLOW_BLEND_INTO)
    end

    if carrying and not state.carryConcealed then
        state.carryConcealed = true
        state.concealedUntil = elapsed + concealSeconds
        say(area, man206QuestActorId, text.SYLPHS_MAGICKS_ALLOW_BLEND_INTO)
    end

    if carrying then
        if isNearStation(owner, stationsByUniqueId.Flaxio) then
            content:raiseWithResend(state, 'deliverySignalledAt',
                bahamut.instance.outcomes.SimpleContentMan20601.winSignal, elapsed)
        end

        return
    end

    if groveSeen then
        if isNearStation(owner, stationsByUniqueId.Dokixia) then
            content:raiseWithResend(state, 'pickupSignalledAt', 'man206PodlingPickup', elapsed)
        end

        return
    end

    if bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, groveScenePoint.x, groveScenePoint.z) <= groveSceneRadius then
        content:raiseWithResend(state, 'groveSignalledAt', 'man206GroveScene', elapsed)
    end
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local owner = content:firstPlayer(area)
    local mobs = area:getMobs()
    local allies = area:getAllies()

    if not owner then return end

    local state = content:runOf(area)
    if not state or state.done then return end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    if elapsed >= dutyLimitSeconds then
        groveFail(state, area, starterPlayer)
        return
    end

    -- No capture runs past the first reminder, so the thresholds follow the
    -- sibling duties rather than an observed countdown.
    content:sendReminders(state, area, elapsed)

    -- getAllies() lists the companion beside the ring, but the session lookup by id
    -- (getActorInInstance, src/map/lua/lua_handle_resolver.cpp) needs no scan.
    local companion = starterPlayer:getActorInInstance(state.companionId)
    if companion == nil or not bahamut.utils.hasLivePosition(companion) or not bahamut.utils.hasLivePosition(owner) then
        -- Pre-apply tick: a content spawn reaches the session on a later tick.
        return
    end

    local ring = nil
    for i = 1, #allies do
        local ally = allies[i]
        if ally ~= nil and state.ringActorId ~= nil and ally.actorId == state.ringActorId then
            ring = ally
        end
    end

    content:sendEntryLines(state, area, elapsed, entryLines)

    -- Concealment resolves before detection, because an aura taken this tick is
    -- what releases a sentry already in pursuit.
    local lostQuarry = runConcealment(state, area, starterPlayer, elapsed)
    local concealed = state.concealedUntil ~= nil and elapsed < state.concealedUntil
    local nearUnengaged = runDetection(state, area, owner, mobs, concealed, lostQuarry)
    bahamut.ally.assist(state, companion, owner, mobs, assistOptions)

    if not state.openingSaid and elapsed >= openingLineSeconds then
        state.openingSaid = true
        say(area, companion.actorId, companionLine(starterPlayer, companionOpeningTextBase))
    end

    if not state.noticeSaid and nearUnengaged then
        state.noticeSaid = true
        say(area, companion.actorId, companionLine(starterPlayer, companionNoticeTextBase))
    end

    -- The knocked-out pack 551-559 is never sent: no capture reads it.

    -- The per-tick moveTo would undo the engine's chase. isEngaged reads false
    -- a tick or more after a release, once the combatEngaged mirror catches up.
    if state.companionTarget == nil and not companion:isEngaged() then
        bahamut.ally.follow(companion, owner, companionLeadDistance, runStep)
    end

    if ring ~= nil then
        ring:moveTo(companion.positionX, companion.positionY, companion.positionZ, 0.000, bahamut.actorState.ACTIVE)
    end

    if bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, companion.positionX, companion.positionZ) > companionFailDistance then
        state.awayTicks = state.awayTicks + 1
        if state.awayTicks >= companionFailTicks then
            groveFail(state, area, starterPlayer)
        end

        return
    end

    state.awayTicks = 0

    -- The hand-overs wait for the pair: a raise on the fail tick would kick a
    -- scene into the ejection.
    runSignals(state, area, starterPlayer, owner, elapsed)
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state and not state.done then
        groveFail(state, contentArea, player)
    end
end

return content
