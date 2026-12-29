-----------------------------------
-- Content: SimpleContentBrd0j101
-- Quest: A Song of Bards and Bowmen, zone 154
-- Wiki: https://bahamut.miraheze.org/wiki/A_Song_of_Bards_and_Bowmen
-- Defeat four Qiqirn shirrers.
-----------------------------------

local contentName = 'SimpleContentBrd0j101'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.job.bard.A_SONG_OF_BARDS_AND_BOWMEN
local questActorId = bahamut.actorId.QUEST_MASK + questId

-- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60

-- Failure restores the duty's journal phase, and Prog stays at the fight.
local retryPhase = 2
-- CALIBRATION: the Warrior capture's gap from the last kill to the notice, rounded to the tick.
local settleDelaySeconds = 5
-- CALIBRATION: a win the quest has not closed by now fails, so a lost waiter cannot hold the party.
local winDeadlineSeconds = 60
-- The centre is the quest marker. CALIBRATION: the radius and the leash delay.
local boundary = { x = 1540.31, z = 1018.76 }
local boundaryRadius = 45
local leashTicks = 10
-- CALIBRATION: past the entry's radius-6 push circle, so a failed run is not re-entered at once.
local publicEject = { x = 1540.310, y = 0.210, z = 1006.760, rot = 0 }

-- Population bindings: bahamut:data/zones/south_shroud/mobs.yaml.
local spawnIds =
{
    bahamut.battleNpcSpawn.SOUTH_SHROUD.QIQIRN_SHIRRER_1,
    bahamut.battleNpcSpawn.SOUTH_SHROUD.QIQIRN_SHIRRER_2,
    bahamut.battleNpcSpawn.SOUTH_SHROUD.QIQIRN_SHIRRER_3,
    bahamut.battleNpcSpawn.SOUTH_SHROUD.QIQIRN_SHIRRER_4,
}

-- CALIBRATION: the sibling duties' bind, objective and timer lines.
local entryLines =
{
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.QIQIRN_SHIRRER, #spawnIds },
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.TIME_REMAINING,         dutyLimitMinutes,                   at = 5 },
}

local function failDuty(state, area, player, eject)
    -- A run already past the fight keeps its journal.
    if player:getCharVar('Quest[' .. questId .. ']Prog') == 20 then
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

    -- An open win scene is the quest still closing the run.
    if state.winSignalledAt ~= nil and elapsed - state.winSignalledAt >= winDeadlineSeconds and
        starterPlayer:getEventName() ~= 'noticeEvent' then
        failDuty(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    if elapsed - state.defeatedAt >= settleDelaySeconds then
        -- CALIBRATION: a starter down at the win is raised for the scene.
        if starterPlayer:isDead() then
            starterPlayer:raise()
        end

        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentBrd0j101.winSignal, elapsed)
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
