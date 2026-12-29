-----------------------------------
-- Content: SimpleContentMnk0j101
-- Quest: Brother from Another Mother phase 1, zone 171
-- Wiki: https://bahamut.miraheze.org/wiki/Brother_from_Another_Mother
-- Defeat three runagate imps.
-----------------------------------

local contentName = 'SimpleContentMnk0j101'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.job.monk.BROTHER_FROM_ANOTHER_MOTHER
local questActorId = bahamut.actorId.QUEST_MASK + questId

-- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60

-- Failure restores the duty's journal phase, and Prog stays at the fight.
local retryPhase = 1
-- CALIBRATION: the pause from the last kill to the objectives line.
local settleDelaySeconds = 5
-- CALIBRATION: ends a won run whose scene never opens. An open scene is left to the player.
local winDeadlineSeconds = 60
-- The centre is the client quest marker. CALIBRATION: the radius and the leash delay.
local boundary = { x = 1283.36, z = -155.49 }
local boundaryRadius = 45
local leashTicks = 10
-- CALIBRATION: past the entry's radius-6 push circle and clear of the field enemies.
local publicEject = { x = 1283.360, y = 256.630, z = -127.500, rot = 3.142 }
-- The imps are aggressive on the wiki. CALIBRATION: the range.
local sightRange = 15

-- Population bindings: bahamut:data/zones/eastern_thanalan/mobs.yaml.
local spawnIds =
{
    bahamut.battleNpcSpawn.EASTERN_THANALAN.RUNAGATE_IMP_1,
    bahamut.battleNpcSpawn.EASTERN_THANALAN.RUNAGATE_IMP_2,
    bahamut.battleNpcSpawn.EASTERN_THANALAN.RUNAGATE_IMP_3,
}

-- The Black Mage duty's order: objective, instance line, timer.
local entryLines =
{
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.RUNAGATE_IMP, #spawnIds },
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.TIME_REMAINING,         dutyLimitMinutes,                 at = 5 },
}

local function failDuty(state, area, player, eject, left)
    -- A won run keeps its journal: a settlement whose reply was lost has already removed the quest.
    if state.defeatedAt == nil and player:getCharVar('Quest[' .. questId .. ']Prog') == 10 then
        area:setQuestPhase(questActorId, retryPhase)
    end

    if left then
        content:sendLine(area, bahamut.gameMessage.M34_HAVE_LEFT_INSTANCE)
    end

    content:finishRun(state, area, player, eject and publicEject or nil)
end

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        questRun = starterPlayer:getQuest(questId),
        done = false,
        tickCount = 0,
        awayTicks = 0,
        engaged = false,
        defeatedAt = nil,
        winSignalledAt = nil,
    }
    content:begin(contentArea, state)
    director:addMember(starterPlayer)
    director:addMember(director)
    if not content:spawnTargets(state, contentArea, director, spawnIds) then
        failDuty(state, contentArea, starterPlayer, true)
        return
    end

    director:startContentGroup()
end

-- The engine's passive sight pass skips content battle NPCs. The test is its own:
-- range and the forward half-plane (findPassiveTarget, src/map/mob/mob_detection.cpp).
local function sightedPlayer(state, area, alive)
    local players = content:livePlayers(area)
    for _, actorId in ipairs(state.targets) do
        local mob = alive[actorId]
        if mob ~= nil and bahamut.utils.hasLivePosition(mob) then
            for _, player in ipairs(players) do
                local dx = player.positionX - mob.positionX
                local dz = player.positionZ - mob.positionZ
                if math.sqrt(dx * dx + dz * dz) <= sightRange and
                    dx * math.sin(mob.rotation) + dz * math.cos(mob.rotation) >= 0 then
                    return player
                end
            end
        end
    end

    return nil
end

-- They stand idle until one sees a participant or is hit, then all attack. One
-- that drops its target is sent at a participant still standing. The linking is inferred.
local function driveEnemies(state, area, alive)
    for _, actorId in ipairs(state.targets) do
        local mob = alive[actorId]
        if state.defeated[actorId] or
            mob ~= nil and (mob:isEngaged() or mob:getHP() < mob:getMaxHP()) then
            state.engaged = true
        end
    end

    local target
    if not state.engaged then
        target = sightedPlayer(state, area, alive)
        if target == nil then
            return
        end

        state.engaged = true
    end

    target = target or content:firstPlayer(area)
    if target == nil then
        return
    end

    for _, actorId in ipairs(state.targets) do
        local mob = alive[actorId]
        if mob ~= nil and not mob:isEngaged() then
            bahamut.ally.engageTarget(mob, target)
        end
    end
end

function content.onUpdate(starterPlayer, area)
    if area == nil then return end

    local state = content:runOf(area)
    if state and state.done then return end

    if content:closeIfOwnerGone(starterPlayer, area) then return end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    -- An abandoned or replaced quest run ends its duty.
    if state.questRun == nil or not state.questRun:isValid() then
        failDuty(state, area, starterPlayer, true)
        return
    end

    -- The roster is read first, so a last kill beats the clock and a knockout.
    local alive = content:mobsById(area:getMobs())
    local remaining = content:targetsRemain(state, starterPlayer, alive)
    if not remaining then
        state.defeatedAt = state.defeatedAt or elapsed
    end

    -- A won fight no longer fails that way: the scene outlasts the clock.
    if state.defeatedAt == nil then
        -- A downed starter fails only when no participant is left standing (inferred).
        if starterPlayer:isDead() and content:firstPlayer(area) == nil then
            failDuty(state, area, starterPlayer, false)
            return
        end

        if elapsed >= dutyLimitSeconds then
            failDuty(state, area, starterPlayer, not starterPlayer:isDead())
            return
        end

        if not starterPlayer:isDead() then
            local pos = starterPlayer:getPos()
            local offset = math.sqrt((pos[0] - boundary.x) ^ 2 + (pos[2] - boundary.z) ^ 2)
            local _, expired = content:checkLeash(state, area, offset, boundaryRadius, leashTicks)
            if expired then
                failDuty(state, area, starterPlayer, true, true)
                return
            end
        end
    elseif state.winSignalledAt ~= nil and elapsed - state.winSignalledAt >= winDeadlineSeconds and
        starterPlayer:getEventName() ~= 'noticeEvent' then
        failDuty(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)
    content:sendReminders(state, area, elapsed)

    if remaining then
        driveEnemies(state, area, alive)
        return
    end

    if elapsed - state.defeatedAt >= settleDelaySeconds then
        -- CALIBRATION: a starter down at the win is raised for the scene.
        if starterPlayer:isDead() then
            starterPlayer:raise()
        end

        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentMnk0j101.winSignal, elapsed)
    end
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state == nil or state.done then return end

    -- The native abort has already cleared the session's parked waits.
    if content:ownerPresent(player, contentArea) then
        failDuty(state, contentArea, player, true)
    else
        content:finishWithoutOwner(player, contentArea)
    end
end

return content
