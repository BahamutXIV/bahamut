-----------------------------------
-- Content: SimpleContentWar0j101
-- Quest: Pride and Duty phase 1, zone 172
-- Wiki: https://bahamut.miraheze.org/wiki/Pride_and_Duty
-- Defeat four antling workers.
-----------------------------------

local contentName = 'SimpleContentWar0j101'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.job.warrior.PRIDE_AND_DUTY_WILL_TAKE_YOU_FROM_THE_MOUNTAIN
local questActorId = bahamut.actorId.QUEST_MASK + questId

-- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60

-- Failure restores the duty's journal phase, and Prog stays at the fight.
local retryPhase = 1
-- CALIBRATION: the captured gap from the last kill to the notice, rounded to the tick.
local settleDelaySeconds = 5
-- CALIBRATION: a win the quest has not closed by now fails, so a lost waiter cannot hold the party.
local winDeadlineSeconds = 60
-- The centre is the captured boundary object. CALIBRATION: the radius and the leash delay.
local boundary = { x = -1089.93, z = 9.49 }
local boundaryRadius = 45
local leashTicks = 10
-- CALIBRATION: past the entry's radius-6 push circle, so a failed run is not re-entered at once.
local publicEject = { x = -1090.640, y = 56.660, z = 51.220, rot = 3.142 }

-- Population bindings: bahamut:data/zones/western_thanalan/mobs.yaml.
local spawnIds =
{
    bahamut.battleNpcSpawn.WESTERN_THANALAN.ANTLING_WORKER_1,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.ANTLING_WORKER_2,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.ANTLING_WORKER_3,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.ANTLING_WORKER_4,
}

-- CALIBRATION: the sibling duties' bind, objective and timer lines.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.ANTLING_WORKER, #spawnIds },
    { bahamut.gameMessage.TIME_REMAINING,         dutyLimitMinutes },
}

local function failDuty(state, area, player, eject)
    -- A run already past the fight keeps its journal.
    if player:getCharVar('Quest[' .. questId .. ']Prog') == 10 then
        area:setQuestPhase(questActorId, retryPhase)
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

-- They stand idle until one is hit, then all four attack. One that drops its
-- target is sent at a participant still standing.
local function driveEnemies(state, area, alive)
    for _, actorId in ipairs(state.targets) do
        local mob = alive[actorId]
        if state.defeated[actorId] or
            mob ~= nil and (mob:isEngaged() or mob:getHP() < mob:getMaxHP()) then
            state.engaged = true
        end
    end

    if not state.engaged then
        return
    end

    local target = content:firstPlayer(area)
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

    -- The roster is read first, so a last kill beats a knockout or the limit in the same tick.
    local alive = content:mobsById(area:getMobs())
    local targetsRemain = content:targetsRemain(state, starterPlayer, alive)
    if not targetsRemain then
        state.defeatedAt = state.defeatedAt or elapsed
    end

    -- A downed starter fails only when no participant is left standing. INFERRED,
    -- the failing case is not captured. A won fight no longer fails on a knockout.
    if state.defeatedAt == nil and starterPlayer:isDead() and content:firstPlayer(area) == nil then
        failDuty(state, area, starterPlayer, false)
        return
    end

    if state.defeatedAt == nil and elapsed >= dutyLimitSeconds then
        failDuty(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    if state.defeatedAt == nil and not starterPlayer:isDead() then
        local pos = starterPlayer:getPos()
        local offset = math.sqrt((pos[0] - boundary.x) ^ 2 + (pos[2] - boundary.z) ^ 2)
        local _, expired = content:checkLeash(state, area, offset, boundaryRadius, leashTicks)
        if expired then
            failDuty(state, area, starterPlayer, true)
            return
        end
    end

    content:sendEntryLines(state, area, elapsed, entryLines)
    content:sendReminders(state, area, elapsed)

    if targetsRemain then
        driveEnemies(state, area, alive)
        return
    end

    if state.winSignalledAt ~= nil and elapsed - state.winSignalledAt >= winDeadlineSeconds then
        failDuty(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    if elapsed - state.defeatedAt >= settleDelaySeconds then
        -- CALIBRATION: a starter down at the win is raised for the scene.
        if starterPlayer:isDead() then
            starterPlayer:raise()
        end

        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentWar0j101.winSignal, elapsed)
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
