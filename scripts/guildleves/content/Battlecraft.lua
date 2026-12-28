-----------------------------------
-- Guildleve battlecraft content
-- Content route for regional kill definitions with a target population. Staged
-- waves and their circles, fleeing runners, revealed decoy pairs, called adds,
-- allies, search points, supply charges and a timed defense are each optional,
-- driven by the stages, stage_markers, runner or runners, reveal, adds, allies,
-- points, supply and survive blocks. The native roster counts only released
-- hostiles.
-----------------------------------

local content = GuildleveContent:new { name = 'GuildleveBattlecraft' }

-- The native area owner binds the attempt to this definition's route.
function content.definitionFor(player)
    local guildleve = player:getGuildleveDirector()
    assert(guildleve ~= nil, 'Guildleve content requires its Director')
    local definition = bahamut.guildleve.getById(guildleve.guildleveId)
    local data = getGuildleveData(guildleve.guildleveId)
    assert(definition ~= nil and data ~= nil and type(data.markerIds) == 'table',
        'Guildleve content requires its registered definition')
    return { guildleveId = definition.guildleveId, spawnIds = data.spawnIds, markerIds = data.markerIds, data = data }
end

function content.create(player, area, director, guildleveId, spawnIds, markerIds)
    local guildleve = player:getGuildleveDirector()
    assert(guildleve ~= nil and guildleve.guildleveId == guildleveId,
        'Guildleve battle belongs to another Director')
    bahamut.guildleve.seatOwner(player, director)
    -- An ID without a spawn row spawns nothing. The aims then stay open until the time limit.
    for _, spawnId in ipairs(spawnIds) do
        local mob = getWorldManager():spawnBattleNpcById(spawnId, area)
        if mob ~= nil then
            director:addMember(mob)
        end
    end

    for _, spawnId in ipairs(markerIds) do
        getWorldManager():spawnBattleNpcById(spawnId, area)
    end

    director:startContentGroup()
end

-- A held run keeps its finished aims open until its summon falls.
function content.update(player, area, director, guildleveId, held)
    local guildleve = player:getGuildleveDirector()
    assert(guildleve ~= nil and guildleve.guildleveId == guildleveId,
        'Guildleve update belongs to another Director')
    if guildleve.isCompleted then
        sendSignal(bahamut.guildleve.completeSignal)
    elseif guildleve.isFailed then
        sendSignal(bahamut.guildleve.timeoutSignal)
    elseif not bahamut.guildleve.timeoutIfExpired(player, guildleve) and guildleve.aimsComplete and not held then
        guildleve:endGuildleve(true)
        sendSignal(bahamut.guildleve.completeSignal)
    end
end

function content.abort(player, area, director)
    local guildleve = player:getGuildleveDirector()
    assert(guildleve ~= nil, 'Guildleve abort requires its Director')
    guildleve:abandonGuildleve()
    area:contentFinished()
    guildleve:endDirector()
end

-- Walking speed of an ordinary mob in yalms per second, scaled by the leve's
-- multiplier, and the longest elapsed time one step may cover.
local walkSpeed = 3
local maxStepSeconds = 1

local function isLive(state, actorId)
    return state.live[actorId] ~= nil
end

-- A spawned actor reads as defeated once it is no longer live and either was
-- seen live or was spawned by an earlier update, so a spawn still waiting on
-- the native side is not counted but a quick kill is.
local function isDefeated(state, actorId)
    return state.seen[actorId] == true and not isLive(state, actorId)
end

local function allDefeated(state, spawnIds)
    for _, spawnId in ipairs(spawnIds) do
        local actorId = state.actors[spawnId]
        if actorId == nil or not isDefeated(state, actorId) then
            return false
        end
    end

    return true
end

local function spawnAll(state, area, director, spawnIds)
    for _, spawnId in ipairs(spawnIds) do
        local mob = getWorldManager():spawnBattleNpcById(spawnId, area)
        assert(mob ~= nil, 'Guildleve target failed to spawn')
        director:addMember(mob)
        state.actors[spawnId] = mob.actorId
        state.handles[spawnId] = mob
        state.spawnRound[mob.actorId] = state.round
    end
end

local function refreshLive(state, area)
    local live = {}
    for _, mob in ipairs(content:listOf(area:getMobs())) do
        live[mob.actorId] = mob
        state.seen[mob.actorId] = true
    end

    -- Spawns of an earlier update are registered natively by now.
    for actorId, round in pairs(state.spawnRound) do
        if round < state.round then
            state.seen[actorId] = true
        end
    end

    state.live = live
end

local function releaseStage(state, area, director, index)
    state.released[index] = true
    spawnAll(state, area, director, state.data.stages[index])
    refreshLive(state, area)
end

local function setProtected(mob, protected)
    mob:setMod(bahamut.modifier.MINIMUM_HP_LOCK, protected and 1 or 0)
    mob:setMobMod(bahamut.mobModifier.NO_AUTO_ATTACK, protected and 1 or 0)
    mob:setMobMod(bahamut.mobModifier.NO_MOVE, protected and 1 or 0)
    mob:setAttackable(not protected)
    mob:setTargetable(not protected)
end

local function pathLength(path)
    local total = 0
    for index = 2, #path do
        local a, b = path[index - 1], path[index]
        total = total + math.sqrt((b.x - a.x) ^ 2 + (b.y - a.y) ^ 2 + (b.z - a.z) ^ 2)
    end

    return total
end

-- The point and heading at a distance along the polyline, clamped to its end.
local function pointAt(path, distance)
    for index = 2, #path do
        local a, b = path[index - 1], path[index]
        local length = math.sqrt((b.x - a.x) ^ 2 + (b.y - a.y) ^ 2 + (b.z - a.z) ^ 2)
        if distance <= length or index == #path then
            local t = length > 0 and math.min(1, distance / length) or 1
            return a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                math.atan2(b.x - a.x, b.z - a.z)
        end

        distance = distance - length
    end
end

local function runnerStageDone(state, runner)
    for index = 1, runner.stage - 1 do
        if not allDefeated(state, state.data.stages[index]) then
            return false
        end
    end

    return true
end

-- The aim mobs of the stages before the runner's, defeated so far.
local function defeatedBeforeRunner(state, runner)
    local count = 0
    for index = 1, runner.stage - 1 do
        for _, spawnId in ipairs(state.data.stages[index]) do
            local actorId = state.actors[spawnId]
            if actorId ~= nil and isDefeated(state, actorId) then
                count = count + 1
            end
        end
    end

    return count
end

local function liveBeforeRunner(state, runner)
    local count = 0
    for index = 1, runner.stage - 1 do
        for _, spawnId in ipairs(state.data.stages[index]) do
            local actorId = state.actors[spawnId]
            if actorId ~= nil and isLive(state, actorId) then
                count = count + 1
            end
        end
    end

    return count
end

-- The circle anchors are non-hostile actors, readable once natively spawned.
local function anchorOf(state, area, index)
    local actorId = state.anchors[index]
    for _, ally in ipairs(content:listOf(area:getAllies())) do
        if ally.actorId == actorId then
            return ally
        end
    end

    return nil
end

local function endFlee(state, slot, player, area, director, guildleve)
    local run = state.runs[slot]
    local flee = run.flee
    run.flee = nil
    run.fled = true
    local mob = state.live[flee.actorId]
    if mob ~= nil then
        setProtected(mob, false)
    end

    local runner = state.runners[slot]
    -- Stage circles follow the release. Without them the main circle moves to the runner's marker.
    local anchor = state.data.stageMarkers == nil and anchorOf(state, area, runner.marker) or nil
    if anchor ~= nil then
        guildleve:updateMarkers(0, anchor.positionX, anchor.positionY, anchor.positionZ)
    end

    releaseStage(state, area, director, runner.stage)
    content:sendLine(area, bahamut.gameMessage.M50_ENEMY_APPEARS)
    if mob ~= nil then
        mob:engage(player)
    end
end

local function startFlee(state, slot, player, area, director, guildleve, mob, now)
    local runner = state.runners[slot]
    local run = state.runs[slot]
    content:sendLine(area, bahamut.gameMessage.M50_ENEMY_ATTEMPTING_FLEE)
    if type(runner.path) ~= 'table' or #runner.path < 2 then
        -- An unusable route releases the runner in place instead of failing.
        run.flee = { actorId = mob.actorId }
        endFlee(state, slot, player, area, director, guildleve)
        return
    end

    setProtected(mob, true)
    mob:clearEnmity()
    run.flee =
    {
        actorId = mob.actorId,
        distance = 0,
        length = pathLength(runner.path),
        lastTime = now,
    }
end

local function stepFlee(state, slot, player, area, director, guildleve, now)
    local run = state.runs[slot]
    local runner = state.runners[slot]
    local flee = run.flee
    local mob = state.live[flee.actorId]
    if mob == nil then
        run.flee = nil
        run.fled = true
        releaseStage(state, area, director, runner.stage)
        return
    end

    local delta = math.min(maxStepSeconds, math.max(0, now - flee.lastTime))
    flee.lastTime = now
    flee.distance = math.min(flee.length, flee.distance + walkSpeed * runner.speedMultiplier * delta)
    local x, y, z, rotation = pointAt(runner.path, flee.distance)
    if flee.distance >= flee.length then
        local last = runner.path[#runner.path]
        x, y, z = last.x, last.y, last.z
    end

    mob:moveTo(x, y, z, rotation, bahamut.actorState.ACTIVE)
    if flee.distance >= flee.length then
        endFlee(state, slot, player, area, director, guildleve)
    end
end

-- The runner flees once the defeat total is reached, or it is the last live mob of the stages
-- before its release, and then only once its HP is at or below the threshold.
local function shouldFlee(state, runner, mob)
    local defeated = defeatedBeforeRunner(state, runner)
    if defeated < runner.fleeAt and not (defeated >= 1 and liveBeforeRunner(state, runner) <= 1) then
        return false
    end

    return runner.hpAtMost == nil or (mob.hpMax > 0 and mob.hp * 100 <= runner.hpAtMost * mob.hpMax)
end

-- One runner flees at a time. A later runner waits for the stage before its own release.
local function tickRunners(state, player, area, director, guildleve, now)
    for slot in ipairs(state.runners) do
        if state.runs[slot].flee ~= nil then
            stepFlee(state, slot, player, area, director, guildleve, now)
            return
        end
    end

    for slot, runner in ipairs(state.runners) do
        local run = state.runs[slot]
        if not run.fled and not state.released[runner.stage] and state.released[runner.stage - 1] then
            local mob = state.live[state.actors[runner.battleNpcId]]
            if mob ~= nil and shouldFlee(state, runner, mob) then
                startFlee(state, slot, player, area, director, guildleve, mob, now)
                return
            end
        end
    end
end

local function runnerReleasing(state, index)
    for slot, runner in ipairs(state.runners) do
        if runner.stage == index then
            return slot, runner
        end
    end

    return nil
end

local function tickStages(state, area, director)
    local stages = state.data.stages
    for index = 2, #stages do
        if not state.released[index] and state.released[index - 1] and allDefeated(state, stages[index - 1]) then
            -- A runner's stage is released by the flee unless the runner fell first.
            local slot, runner = runnerReleasing(state, index)
            if slot == nil or (state.runs[slot].flee == nil and runnerStageDone(state, runner)) then
                releaseStage(state, area, director, index)
            end
        end
    end
end

-- A released stage with a live member shows its circle. Every other circle is hidden.
local function syncMarkers(state, area, guildleve)
    local active = {}
    for index, stage in ipairs(state.data.stages) do
        if state.released[index] and not allDefeated(state, stage) then
            active[state.data.stageMarkers[index]] = true
        end
    end

    for slot = 1, 3 do
        local wanted = active[slot] == true
        if state.shown[slot] ~= wanted then
            local anchor = anchorOf(state, area, slot)
            if not wanted then
                guildleve:updateMarkers(slot - 1, 0, 0, 0)
                state.shown[slot] = false
            elseif anchor ~= nil then
                guildleve:updateMarkers(slot - 1, anchor.positionX, anchor.positionY, anchor.positionZ)
                state.shown[slot] = true
            end
        end
    end
end

local function pairRevealed(state, pair)
    for _, spawnId in ipairs(pair.decoys) do
        local actorId = state.actors[spawnId]
        local mob = actorId ~= nil and state.live[actorId] or nil
        if mob ~= nil and mob.hp < mob.hpMax then
            return true
        end

        if actorId ~= nil and isDefeated(state, actorId) then
            return true
        end
    end

    return false
end

-- Revealed mobs are engaged on the first update that lists them live.
local function engagePending(state, player)
    local waiting = {}
    for _, actorId in ipairs(state.toEngage) do
        local mob = state.live[actorId]
        if mob ~= nil then
            mob:engage(player)
        elseif not isDefeated(state, actorId) then
            waiting[#waiting + 1] = actorId
        end
    end

    state.toEngage = waiting
end

local function anyLive(state, spawnIds)
    for _, spawnId in ipairs(spawnIds) do
        local actorId = state.actors[spawnId]
        if actorId ~= nil and isLive(state, actorId) then
            return true
        end
    end

    return false
end

local function defeatedCount(state, spawnIds)
    local count = 0
    for _, spawnId in ipairs(spawnIds) do
        local actorId = state.actors[spawnId]
        if actorId ~= nil and isDefeated(state, actorId) then
            count = count + 1
        end
    end

    return count
end

local function addReady(state, rule, guildleve, fired)
    if rule.on == 'health' then
        local actorId = state.actors[rule.watch]
        local mob = actorId ~= nil and state.live[actorId] or nil
        if mob ~= nil then
            return mob.hpMax > 0 and mob.hp * 100 <= rule.hpAtMost * mob.hpMax
        end

        -- The watched enemy falling before the first call still calls the add.
        return rule.onDeath and fired == 0 and actorId ~= nil and isDefeated(state, actorId)
    elseif rule.on == 'kills' then
        return defeatedCount(state, rule.countIds) >= rule.atLeast
    elseif rule.on == 'aim' then
        return (state.credit[rule.aim] or 0) >= state.data['aim' .. rule.aim]
    elseif rule.on == 'point' then
        local point = state.points[rule.point]
        return point.passed and allDefeated(state, state.data.points[rule.point].ids)
    end

    return guildleve.aimsComplete
end

-- A protected point spawn cannot fall until a health rule watching it calls its reinforcements.
local function setHpLock(state, spawnIds, locked)
    for _, spawnId in ipairs(spawnIds) do
        local actorId = state.actors[spawnId]
        if actorId ~= nil then
            state.locked[actorId] = locked or nil
            -- A fresh spawn is not listed live yet. Its spawn handle takes the lock before any hit lands.
            local mob = state.live[actorId] or state.handles[spawnId]
            if mob ~= nil then
                mob:setMod(bahamut.modifier.MINIMUM_HP_LOCK, locked and 1 or 0)
            end
        end
    end
end

local function releaseProtected(state, watch)
    for index, rule in ipairs(state.data.points or {}) do
        if rule.protect then
            for _, spawnId in ipairs(rule.ids) do
                if spawnId == watch then
                    setHpLock(state, rule.ids, false)
                    state.points[index].released = true
                end
            end
        end
    end
end

-- A lock set on a spawn the native side has not registered yet is applied once it reads live.
local function applyHpLocks(state)
    for actorId in pairs(state.locked) do
        local mob = state.live[actorId]
        if mob ~= nil then
            mob:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
        end
    end
end

-- Seconds before an unconfirmed ally or script credit is sent again.
local allyCreditRetrySeconds = 5

-- A count the script owns: a point find or a fallen credit group.
local function creditPoint(state, guildleve, aim, now)
    state.credit[aim] = math.min((state.credit[aim] or 0) + 1, state.data['aim' .. aim])
    state.creditSent[aim] = now
    guildleve:updateAimNumNow(aim - 1, state.credit[aim])
end

-- As with an ally aim, a script credit is sent again while the leve stays open, so a failed
-- journal save cannot strand it.
local function resendCredits(state, guildleve, now)
    for aim, value in pairs(state.credit) do
        if not guildleve.aimsComplete and now - state.creditSent[aim] >= allyCreditRetrySeconds then
            state.creditSent[aim] = now
            guildleve:updateAimNumNow(aim - 1, value)
        end
    end
end

-- A rule calls its adds once, or again after its cooldown, and only while none of them is live.
-- Later calls of a repeating rule use its ambient repeat IDs. An ambient actor that fell is
-- removed before it spawns again.
local function tickAdds(state, player, area, director, guildleve, now)
    for index, rule in ipairs(state.data.adds) do
        local fired = state.addFired[index] or 0
        local last = state.addLast[index]
        if (fired == 0 or rule.cooldown > 0) and (last == nil or now - last >= rule.cooldown)
            and not anyLive(state, rule.ids) and not anyLive(state, rule.repeatIds)
            and addReady(state, rule, guildleve, fired) then
            local spawnIds = rule.ids
            if fired > 0 and #rule.repeatIds > 0 then
                spawnIds = rule.repeatIds
            end

            for _, spawnId in ipairs(spawnIds) do
                local actorId = state.actors[spawnId]
                if actorId ~= nil then
                    getWorldManager():despawnActor(actorId)
                    state.actors[spawnId] = nil
                    state.spawnRound[actorId] = nil
                    state.seen[actorId] = nil
                end
            end

            spawnAll(state, area, director, spawnIds)
            for _, spawnId in ipairs(spawnIds) do
                state.toEngage[#state.toEngage + 1] = state.actors[spawnId]
            end

            state.addFired[index] = fired + 1
            state.addLast[index] = now
            if rule.on == 'health' then
                releaseProtected(state, rule.watch)
            end

            content:sendLine(area, bahamut.gameMessage.M50_ENEMY_APPEARS)
        end

        -- A released group that has fallen counts once toward its aim.
        if rule.creditAim ~= nil and state.addFired[index] ~= nil and not state.addCredited[index]
            and allDefeated(state, rule.ids) then
            state.addCredited[index] = true
            creditPoint(state, guildleve, rule.creditAim, now)
        end
    end
end

-- A completion-holding rule keeps the leve open until it has called its summon and the summon fell.
-- A defense holds until its clock runs out.
local function completionHeld(state)
    for index, rule in ipairs(state.data.adds or {}) do
        if rule.holdCompletion and ((state.addFired[index] or 0) == 0 or not allDefeated(state, rule.ids)) then
            return true
        end
    end

    return state.data.survive ~= nil and not state.survive.finished
end

local function findAlly(area, actorId)
    for _, ally in ipairs(content:listOf(area:getAllies())) do
        if ally.actorId == actorId then
            return ally
        end
    end

    return nil
end

-- True while every ally of the aim stands.
local function aimAlliesStanding(state, area, aim)
    for index, other in ipairs(state.data.allies) do
        if other.aim == aim and findAlly(area, state.allyActors[index]) == nil then
            return false
        end
    end

    return true
end

-- An ally fights the nearest live enemy, fails the leve when it falls before the aims are
-- done if required, and credits its aim once every other aim member has fallen while all of
-- its allies stand. The credit repeats until the aims read complete. The row 4 ally also feeds
-- the HP bar. True when the leve failed.
local function tickAllies(state, area, guildleve, now)
    for index, rule in ipairs(state.data.allies) do
        local ally = findAlly(area, state.allyActors[index])
        if rule.aim == 4 and state.allySeen[index] and not guildleve.aimsComplete then
            local percent = 0
            if ally ~= nil then
                percent = math.min(100, math.max(0, math.ceil(ally.hp * 100 / math.max(1, ally.hpMax))))
            end

            if percent ~= (state.allyHp or 100) then
                state.allyHp = percent
                guildleve:updateWork(5, percent, 0)
            end
        end

        if ally ~= nil then
            state.allySeen[index] = true
            if not ally:isEngaged() then
                local nearest, best = nil, nil
                for _, mob in pairs(state.live) do
                    local distance = (mob.positionX - ally.positionX) ^ 2 + (mob.positionZ - ally.positionZ) ^ 2
                    if best == nil or distance < best then
                        nearest, best = mob, distance
                    end
                end

                if nearest ~= nil then
                    ally:engage(nearest)
                end
            end

            local credited = state.allyCredited[index]
            if rule.aim ~= nil and not guildleve.aimsComplete and #rule.creditAfter > 0
                and (credited == nil or now - credited >= allyCreditRetrySeconds)
                and defeatedCount(state, rule.creditAfter) == #rule.creditAfter
                and aimAlliesStanding(state, area, rule.aim) then
                state.allyCredited[index] = now
                local count = 0
                for _, other in ipairs(state.data.allies) do
                    if other.aim == rule.aim then
                        count = count + 1
                    end
                end

                guildleve:updateAimNumNow(rule.aim - 1, count)
            end
        elseif state.allySeen[index] and rule.failOnDeath and not guildleve.aimsComplete then
            guildleve:abandonGuildleve()
            sendSignal(bahamut.guildleve.timeoutSignal)
            return true
        end
    end

    return false
end

-- Reveal decoys and called adds left at completion would attack during reward collection.
local function clearAmbient(state, area)
    state.ambientCleared = true
    refreshLive(state, area)
    local groups = {}
    for _, pair in ipairs(state.data.reveal ~= nil and state.data.reveal.pairs or {}) do
        groups[#groups + 1] = pair.decoys
    end

    for _, rule in ipairs(state.data.adds or {}) do
        groups[#groups + 1] = rule.ids
        groups[#groups + 1] = rule.repeatIds
    end

    for _, rule in ipairs(state.data.points or {}) do
        groups[#groups + 1] = rule.ids
        groups[#groups + 1] = rule.trapIds
    end

    if state.data.supply ~= nil then
        groups[#groups + 1] = state.data.supply.ids
    end

    for _, wave in ipairs(state.data.survive ~= nil and state.data.survive.waves or {}) do
        for _, choice in ipairs(wave.choices) do
            groups[#groups + 1] = choice
        end
    end

    for _, point in ipairs(state.points) do
        if point.actorId ~= nil then
            getWorldManager():despawnActor(point.actorId)
            content:forgetActor(state, point.actorId)
            point.actorId = nil
        end
    end

    for _, spawnIds in ipairs(groups) do
        for _, spawnId in ipairs(spawnIds) do
            local actorId = state.actors[spawnId]
            if actorId ~= nil and isLive(state, actorId) then
                getWorldManager():despawnActor(actorId)
            end
        end
    end
end

local function tickReveal(state, player, area, director)
    for index, pair in ipairs(state.data.reveal.pairs) do
        if state.real[index] and not state.revealed[index] and (state.forced[index] or pairRevealed(state, pair)) then
            state.revealed[index] = true
            for _, spawnId in ipairs(pair.decoys) do
                local actorId = state.actors[spawnId]
                if actorId ~= nil and isLive(state, actorId) then
                    getWorldManager():despawnActor(actorId)
                end
            end

            spawnAll(state, area, director, pair.revealed)
            for _, spawnId in ipairs(pair.revealed) do
                state.toEngage[#state.toEngage + 1] = state.actors[spawnId]
            end

            content:sendLine(area, bahamut.gameMessage.M50_ENEMY_SHOWS_TRUE_FORM)
        end
    end
end

-- Picks which pairs hide a real enemy, uniformly and without repeats.
local function chooseRealPairs(reveal)
    local order = {}
    for index = 1, #reveal.pairs do
        order[index] = index
    end

    for index = #order, 2, -1 do
        local other = math.random(index)
        order[index], order[other] = order[other], order[index]
    end

    local real = {}
    for pick = 1, reveal.realPairs do
        real[order[pick]] = true
    end

    return real
end

-- Spawns the IDs again, removing any earlier actor of the same ID first, and engages them.
local function respawn(state, area, director, spawnIds)
    for _, spawnId in ipairs(spawnIds) do
        local actorId = state.actors[spawnId]
        if actorId ~= nil then
            getWorldManager():despawnActor(actorId)
            state.actors[spawnId] = nil
            state.spawnRound[actorId] = nil
            state.seen[actorId] = nil
            state.locked[actorId] = nil
        end
    end

    spawnAll(state, area, director, spawnIds)
    for _, spawnId in ipairs(spawnIds) do
        state.toEngage[#state.toEngage + 1] = state.actors[spawnId]
    end
end

-- Actor class of /Chara/Npc/Object/GuildleveSearchPoint and the actor name of an examined point.
local pointActorClass = 1200036
local pointActorName = 'GuildlevePoint'

local function horizontalDistance(actor, x, z)
    return math.sqrt((actor.positionX - x) ^ 2 + (actor.positionZ - z) ^ 2)
end

-- A point is open once the one it follows passed and that point's spawns fell, and no trap of
-- its own is still standing.
local function pointOpen(state, index)
    local rule = state.data.points[index]
    local point = state.points[index]
    if point.passed or (point.trapped and not allDefeated(state, rule.trapIds)) then
        return false
    end

    -- A find that credits an aim waits until every staged fight has fallen.
    if rule.credit ~= nil and state.data.stages ~= nil then
        for _, stage in ipairs(state.data.stages) do
            if not allDefeated(state, stage) then
                return false
            end
        end
    end

    if rule.after ~= nil then
        local earlier = state.points[rule.after]
        return earlier.passed and allDefeated(state, state.data.points[rule.after].ids)
    end

    return true
end

local function hidePoint(state, point)
    if point.actorId ~= nil then
        getWorldManager():despawnActor(point.actorId)
        content:forgetActor(state, point.actorId)
        point.actorId = nil
    end

    point.shown = false
end

local function showPoint(state, area, index, guildleve)
    local rule = state.data.points[index]
    local point = state.points[index]
    point.shown = true
    point.trapped = false
    if rule.trigger == 'examine' then
        local actor = area:spawnActor(pointActorClass, pointActorName .. index, rule.x, rule.y, rule.z, 0)
        if actor ~= nil and actor.actorId ~= nil then
            point.actorId = actor.actorId
            content:track(state, actor.actorId)
            state.pointActors[actor.actorId] = index
        end
    else
        -- A reached point carries the main circle, since nothing else shows where it is.
        guildleve:updateMarkers(0, rule.x, rule.y, rule.z)
    end
end

-- A supply without a command is a carried item, which the Hunt row counts.
local function syncSearch(state, guildleve)
    if state.charges ~= state.searchSent or (state.supplyResync and not state.away) then
        guildleve:updateWork(4, state.charges, 0)
        state.searchSent = state.charges
    end

    if not state.away then
        state.supplyResync = false
    end
end

local function syncSupply(state, guildleve)
    local supply = state.data.supply
    if supply == nil then
        return
    end

    if supply.command == nil then
        syncSearch(state, guildleve)
        return
    end

    -- A returning client holds no command, so one with charges is offered again.
    local resync = state.supplyResync and not state.away and state.charges > 0
    if not state.away then
        state.supplyResync = false
    end

    if state.syncedCharges == state.charges and not resync then
        return
    end

    -- The command is offered only while a charge is held.
    if (state.syncedCharges or 0) == 0 or state.charges == 0 or resync then
        guildleve:updateWork(0, state.charges > 0 and supply.command or 0, 0)
    end

    guildleve:updateWork(1, state.charges, 0)
    state.syncedCharges = state.charges
end

-- The Round row counts the passed locations out of all of them.
local function syncRound(state, guildleve)
    if state.away then
        state.roundSent = nil
        return
    end

    local passed = 0
    for _, point in ipairs(state.points) do
        if point.passed then
            passed = passed + 1
        end
    end

    if passed ~= state.roundSent then
        guildleve:updateWork(3, passed, #state.points)
        state.roundSent = passed
    end
end

local function usePoint(state, player, area, director, guildleve, index)
    local rule = state.data.points[index]
    local point = state.points[index]
    if not point.shown or not pointOpen(state, index) then
        return
    end

    -- A point that needs the supply is searched only while a charge is held. The charge stays.
    if rule.needsSupply and state.charges == 0 then
        content:sendLine(area, bahamut.gameMessage.M50_POINT_REQUIRES_FURTHER_INVESTIGATION)
        return
    end

    hidePoint(state, point)
    if math.random(100) > rule.chance then
        point.trapped = true
        content:sendLine(area, bahamut.gameMessage.M50_SEARCH_BUT_UNABLE_FIND_ANYTHING)
        respawn(state, area, director, rule.trapIds)
        -- INFERRED: the captured operand is read as the number of creatures. The sheet text prints none.
        local spawned = #rule.trapIds
        for _, member in ipairs(content:listOf(area:getPlayers())) do
            member:sendUserData('attention', getWorldMaster(), '',
                bahamut.gameMessage.M50_UNEXPECTED_CREATURE_APPEARS, spawned)
        end

        content:sendLine(area, bahamut.gameMessage.M50_UNEXPECTED_CREATURE_APPEARS, spawned)
        return
    end

    point.passed = true
    if rule.credit ~= nil then
        creditPoint(state, guildleve, rule.credit, area.runElapsedSeconds)
    end

    if #rule.ids > 0 then
        respawn(state, area, director, rule.ids)
        if rule.protect then
            setHpLock(state, rule.ids, true)
        end

        content:sendLine(area, bahamut.gameMessage.M50_ENEMY_APPEARS)
    end
end

-- Opens points, applies queued examines and checks reached points against the owner.
local function tickPoints(state, player, area, director, guildleve)
    local requests = state.pointRequests
    state.pointRequests = {}
    for index in ipairs(state.data.points) do
        local point = state.points[index]
        if not point.shown and pointOpen(state, index) then
            showPoint(state, area, index, guildleve)
        end
    end

    for _, index in ipairs(requests) do
        usePoint(state, player, area, director, guildleve, index)
    end

    for index, rule in ipairs(state.data.points) do
        if rule.trigger == 'proximity' and state.points[index].shown and bahamut.utils.hasLivePosition(player)
            and horizontalDistance(player, rule.x, rule.z) <= rule.radius then
            usePoint(state, player, area, director, guildleve, index)
        end
    end
end

-- Each fallen supply actor grants a charge up to the maximum. The supply returns once all fell.
local function tickSupply(state, area, director, guildleve)
    local supply = state.data.supply
    for _, spawnId in ipairs(supply.ids) do
        local actorId = state.actors[spawnId]
        if actorId ~= nil and not state.supplyCounted[actorId] and isDefeated(state, actorId) then
            state.supplyCounted[actorId] = true
            state.charges = math.min(supply.maximum, state.charges + 1)
        end
    end

    if not guildleve.aimsComplete and allDefeated(state, supply.ids) then
        -- A respawned supply actor keeps its actor id, so its next defeat must count again.
        for _, spawnId in ipairs(supply.ids) do
            state.supplyCounted[state.actors[spawnId]] = nil
        end

        respawn(state, area, director, supply.ids)
    end

    syncSupply(state, guildleve)
end

-- A content command on a decoy spends a charge: a real pair shows its true form, a false one
-- turns on the user.
local function tickCommands(state, player, area, director, guildleve)
    local requests = state.commandRequests
    state.commandRequests = {}
    for _, targetActorId in ipairs(requests) do
        for index, pair in ipairs(state.data.reveal.pairs) do
            for _, spawnId in ipairs(pair.decoys) do
                local mob = state.actors[spawnId] == targetActorId and state.live[targetActorId] or nil
                if mob ~= nil and state.charges > 0 and not state.revealed[index] and not state.forced[index] then
                    state.charges = state.charges - 1
                    if state.real[index] then
                        state.forced[index] = true
                    else
                        mob:engage(player)
                    end
                end
            end
        end
    end

    syncSupply(state, guildleve)
end

-- The defense clock runs while the owner stands inside the radius. Waves arrive on it and the
-- final attack, when there is one, comes when it runs out.
local function tickSurvive(state, player, area, director, guildleve, now)
    local rule = state.data.survive
    local clock = state.survive
    local delta = math.min(maxStepSeconds, math.max(0, now - (clock.last or now)))
    clock.last = now
    if clock.finished then
        if clock.resync and not state.away then
            guildleve:updateWork(2, 0, 0)
            clock.resync = false
        end

        return
    end

    -- An away owner keeps its last position, so it must not hold the circle.
    local inside = not state.away and bahamut.utils.hasLivePosition(player)
        and horizontalDistance(player, rule.x, rule.z) <= rule.radius
    if inside ~= clock.inside then
        clock.inside = inside
        if inside or clock.started then
            content:sendLine(area, inside and bahamut.gameMessage.M50_HAVE_ARRIVED_LEVEQUEST_DESTINATION
                or bahamut.gameMessage.M50_HAVE_LEFT_LEVEQUEST_DESTINATION)
        end
    end

    if inside then
        clock.started = true
        clock.elapsed = clock.elapsed + delta
    end

    if not clock.started then
        -- The row reads the full time, stopped, until the owner reaches the circle.
        if not state.away and (clock.resync or clock.sentRemaining == nil) then
            clock.sentRemaining = math.ceil(rule.seconds)
            clock.sentInside = false
            clock.resync = false
            guildleve:updateWork(2, clock.sentRemaining, 1)
        end

        return
    end

    while clock.wave <= #rule.waves and clock.elapsed >= rule.waves[clock.wave].at do
        local choices = rule.waves[clock.wave].choices
        respawn(state, area, director, choices[math.random(#choices)])
        content:sendLine(area, bahamut.gameMessage.M50_ENEMY_APPEARS)
        clock.wave = clock.wave + 1
    end

    local remaining = math.max(0, math.ceil(rule.seconds - clock.elapsed))
    if clock.elapsed >= rule.seconds then
        clock.finished = true
        remaining = 0
        if #rule.final > 0 then
            respawn(state, area, director, rule.final)
            content:sendLine(area, bahamut.gameMessage.M50_ENEMY_APPEARS)
        end
    end

    -- Present participants still get the pause. The owner's copy is sent again on return.
    local resync = clock.resync and not state.away
    if resync or remaining ~= clock.sentRemaining or inside ~= clock.sentInside then
        guildleve:updateWork(2, remaining, inside and 0 or 1)
        clock.sentRemaining = remaining
        clock.sentInside = inside
        if resync then
            clock.resync = false
        end
    end
end

local function createDirected(player, area, director, definition)
    local data = definition.data
    bahamut.guildleve.seatOwner(player, director)
    local runners = data.runners or { data.runner }
    local runs = {}
    for slot in ipairs(runners) do
        runs[slot] = { fled = false }
    end

    local state =
    {
        ownerId = player.actorId,
        data = data,
        countsRounds = bahamut.guildleve.getById(definition.guildleveId).directorClassPath
            == '/Director/Guildleve/PrivateGLBattleRoundNormal',
        actors = {},
        seen = {},
        live = {},
        released = { true },
        revealed = {},
        anchors = {},
        spawnRound = {},
        round = 0,
        toEngage = {},
        runners = runners,
        runs = runs,
        shown = { true, true, true },
        addFired = {},
        addLast = {},
        addCredited = {},
        allyActors = {},
        allySeen = {},
        allyCredited = {},
        locked = {},
        points = {},
        pointActors = {},
        pointRequests = {},
        credit = {},
        creditSent = {},
        charges = 0,
        syncedCharges = 0,
        handles = {},
        supplyCounted = {},
        commandRequests = {},
        forced = {},
        survive = { elapsed = 0, wave = 1, finished = false, started = false },
    }
    for index in ipairs(data.points or {}) do
        state.points[index] = { passed = false, shown = false, trapped = false }
    end

    spawnAll(state, area, director, definition.spawnIds or {})
    if data.supply ~= nil then
        spawnAll(state, area, director, data.supply.ids)
    end

    for index, spawnId in ipairs(definition.markerIds) do
        local anchor = getWorldManager():spawnBattleNpcById(spawnId, area)
        assert(anchor ~= nil, 'Guildleve circle anchor failed to spawn')
        state.anchors[index] = anchor.actorId
    end

    for index, rule in ipairs(data.allies or {}) do
        local ally = getWorldManager():spawnBattleNpcById(rule.battleNpcId, area)
        assert(ally ~= nil, 'Guildleve ally failed to spawn')
        state.allyActors[index] = ally.actorId
        -- Spawns made at creation are registered before the first update, so a missing ally fell.
        state.allySeen[index] = true
    end

    if data.reveal ~= nil then
        state.real = chooseRealPairs(data.reveal)
    end

    director:startContentGroup()
    content:begin(area, state)
end

local function updateDirected(player, area, director, state)
    local guildleve = player:getGuildleveDirector()
    assert(guildleve ~= nil, 'Guildleve update belongs to its Director')
    local data = state.data
    if not guildleve.isCompleted and not guildleve.isFailed then
        state.round = state.round + 1
        -- A reconnected client has lost its work values, so they are sent again once the owner is back.
        state.away = player.isAway == true
        if state.away then
            state.supplyResync = true
            state.survive.resync = true
        end

        refreshLive(state, area)
        engagePending(state, player)
        if data.reveal ~= nil then
            tickReveal(state, player, area, director)
        end

        if data.stages ~= nil then
            if #state.runners > 0 then
                tickRunners(state, player, area, director, guildleve, area.runElapsedSeconds)
            end

            tickStages(state, area, director)
            -- A held run keeps its waves marked until its summon falls.
            if data.stageMarkers ~= nil and (not guildleve.aimsComplete or completionHeld(state)) then
                syncMarkers(state, area, guildleve)
            end
        end

        applyHpLocks(state)
        if data.supply ~= nil then
            tickSupply(state, area, director, guildleve)
            if data.supply.command ~= nil then
                tickCommands(state, player, area, director, guildleve)
            end
        end

        if data.points ~= nil then
            tickPoints(state, player, area, director, guildleve)
            if state.countsRounds then
                syncRound(state, guildleve)
            end
        end

        if data.survive ~= nil then
            tickSurvive(state, player, area, director, guildleve, area.runElapsedSeconds)
        end

        if data.adds ~= nil then
            tickAdds(state, player, area, director, guildleve, area.runElapsedSeconds)
        end

        resendCredits(state, guildleve, area.runElapsedSeconds)
        if data.allies ~= nil and tickAllies(state, area, guildleve, area.runElapsedSeconds) then
            return
        end
    end

    content.update(player, area, director, guildleve.guildleveId, completionHeld(state))
    local ambient = data.reveal ~= nil or data.adds ~= nil or data.points ~= nil or data.supply ~= nil or data.survive ~= nil
    if ambient and guildleve.isCompleted and not state.ambientCleared then
        if data.supply ~= nil and data.supply.command ~= nil and (state.syncedCharges or 0) > 0 then
            guildleve:updateWork(0, 0, 0)
        end

        clearAmbient(state, area)
    end
end

function content.onCreate(player, area, director)
    local definition = content.definitionFor(player)
    -- A defense or a search may start with no target on the field.
    assert(type(definition.spawnIds) == 'table' or definition.data.survive ~= nil or definition.data.points ~= nil,
        'Guildleve battle requires its target roster')
    local data = definition.data
    if data.stages == nil and data.reveal == nil and data.adds == nil and data.allies == nil
        and data.points == nil and data.supply == nil and data.survive == nil then
        content.create(player, area, director, definition.guildleveId, definition.spawnIds, definition.markerIds)
    else
        createDirected(player, area, director, definition)
    end
end

-- Only a run that createDirected began carries state. A plain run has none.
function content.onUpdate(player, area, director)
    local state = content:runOf(area)
    if state ~= nil then
        updateDirected(player, area, director, state)
    else
        content.update(player, area, director, content.definitionFor(player).guildleveId)
    end
end

function content.onAbort(player, area, director)
    content:clearRun(content:runOf(area))
    content.abort(player, area, director)
end

return content
