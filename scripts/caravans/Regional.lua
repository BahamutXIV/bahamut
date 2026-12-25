-----------------------------------
-- Regional chocobo caravan escort
-- Client UI: xivl-client-scripts:docs/content-director-ui-contracts.md.
-----------------------------------

require('globals/caravan')

---@type BahamutContentScript
local content = Caravan:new { name = bahamut.caravan.areaName }

-- Speed, timeout, arrival radius and HP warning thresholds.
local speed = 5
local limitSeconds = 5 * 60
local arrivalRadius = 2

-- Director steps. xivl-client-scripts:docs/director-duty-presentation.md, Caravan escort steps
local step = { COMMENCE = 40, ESCORT = 70, SUCCESS = 80, FAILURE = 90 }

local function close(player, area, state)
    -- Teardown clears the run, so presence is asked before the close.
    local ownerPresent = content:ownerPresent(player, area)
    area:contentFinished()
    if ownerPresent then
        local route = state.route
        getWorldManager():warpToPublicArea(player, route.x, route.y, route.z, route.rot)
    end
end

local function fail(player, area, state)
    state.outcome = false
    local director = area:getContentDirector()
    director:setCaravanStep(step.FAILURE)
    if area.warpComplete then
        director:failCaravan(state.route.reward.greens)
    end

    close(player, area, state)
end

-- The area stays open: each player collects from the leader and leaves by choice.
local function succeed(area, state)
    state.outcome = true
    local route = state.route
    local director = area:getContentDirector()
    director:completeCaravan(route.cargo, route.company, route.offset,
        bahamut.caravan.sealsFor(route, route.cargo))
    director:setCaravanStep(step.SUCCESS)
    -- CALIBRATION: the leader stands at the destination, facing the arriving caravan.
    area:spawnActor(route.leader, 'Caravan_Leader', route.x + math.sin(route.rot) * route.distance, route.y,
        route.z + math.cos(route.rot) * route.distance, route.rot - math.pi)
end

local function occupied(player, area)
    if content:ownerPresent(player, area) then
        return true
    end

    -- The roster lists the owner wherever they are.
    for _, member in ipairs(content:listOf(area:getPlayers())) do
        if member.actorId ~= player.actorId then
            return true
        end
    end

    return false
end

function content.onCreate(player, area, director)
    local route, managerClass = bahamut.caravan.routeForZone(player:getZoneId())
    assert(route)
    local chocobo = assert(getWorldManager().spawnBattleNpcById(route.first, area))
    local manager = assert(area:spawnActor(managerClass, 'Caravan_Manager', route.x, route.y, route.z, route.rot))
    director:addMember(player)
    director:addMember(director)
    director:addMember(chocobo)
    director:addMember(manager)
    director:startContentGroup()
    local now = player:getServerTime()
    content:begin(area,
        {
            route = route,
            ownerId = player.actorId,
            chocoboId = chocobo.actorId,
            finishTime = now + limitSeconds,
            lastTime = 0,
            distance = 0,
            wave = 0,
            waiting = false,
            engaged = {},
            commenced = false,
            managerClass = managerClass,
            previousStart = bahamut.caravan.startedAt[managerClass],
        })
    -- Only a created run uses up the route's start interval.
    bahamut.caravan.startedAt[managerClass] = now
end

-- The spawns queued by onCreate can still be refused, which destroys the area before
-- its first tick. That run gives the start interval back.
local destroy = content.onDestroy
function content.onDestroy(player, area, director)
    local state = content:runOf(area)
    if state and state.managerClass and not state.ticked then
        bahamut.caravan.startedAt[state.managerClass] = state.previousStart
    end

    return destroy(player, area, director)
end

function content.onUpdate(player, area, director)
    local state = content:runOf(area)
    if not state then
        return
    end

    state.ticked = true

    local now = area.runElapsedSeconds
    if state.outcome then
        if now >= limitSeconds or not occupied(player, area) then
            close(player, area, state)
        end

        return
    end

    if not content:ownerPresent(player, area) then
        close(player, area, state)
        return
    end

    if player:isDead() or player:getHP() <= 0 or now >= limitSeconds then
        fail(player, area, state)
        return
    end

    if not area.warpComplete then
        state.lastTime = now
        return
    end

    local chocobo
    for _, ally in ipairs(area:getAllies()) do
        if ally.actorId == state.chocoboId then
            chocobo = ally
        end
    end

    -- Losing the escort fails before any arrival or clear can win.
    if not chocobo or chocobo:getHP() <= 0 then
        fail(player, area, state)
        return
    end

    if state.outcome == false then
        fail(player, area, state)
        return
    end

    local delta = math.max(0, now - state.lastTime)
    state.lastTime = now
    local mobs = area:getMobs()
    for _, mob in ipairs(mobs) do
        if not state.engaged[mob.actorId] then
            state.engaged[mob.actorId] = true
            mob:addBaseEnmity(chocobo)
            mob:engage(chocobo)
        end
    end

    if state.waiting then
        if #mobs == 0 then
            state.waiting = false
        end

        delta = 0
    end

    local route = state.route
    -- Two two-attacker waves at one-third and two-thirds distance.
    local stop = route.distance * (state.wave + 1) / 3
    state.distance = math.min(route.distance, state.distance + speed * delta)
    if state.wave < 2 and state.distance >= stop then
        state.distance = stop
        for index = 1, 2 do
            local mob = assert(getWorldManager().spawnBattleNpcById(route.first + 1 + state.wave * 2 + index - 1, area))
            director:addMember(mob)
        end

        state.wave = state.wave + 1
        state.waiting = true
    end

    local x = route.x + math.sin(route.rot) * state.distance
    local z = route.z + math.cos(route.rot) * state.distance
    chocobo:moveTo(x, route.y, z, route.rot)
    local ratio = chocobo:getHP() / math.max(1, chocobo:getMaxHP())
    local hpStatus = ratio <= 0.25 and 3 or (ratio <= 0.5 and 2 or 1)
    if not state.commenced then
        director:setCaravanStep(step.COMMENCE)
        director:setCaravanStep(step.ESCORT)
        state.commenced = true
    end

    director:updateCaravan(state.finishTime, math.floor(state.distance * 100 / route.distance),
        state.waiting and 2 or 1, hpStatus, x, route.y, z)
    if not state.waiting and state.wave == 2 and route.distance - state.distance <= arrivalRadius then
        succeed(area, state)
    end
end

function content.onAbort(player, area, director)
    local state = content:runOf(area)
    -- An abandoned run sends no outcome step, so the client shows its own abandon banner.
    if state then
        close(player, area, state)
    end
end

return content
