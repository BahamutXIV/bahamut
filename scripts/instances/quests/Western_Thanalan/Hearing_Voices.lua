-----------------------------------
-- Content: SimpleContentBlm0j101
-- Quest: Hearing Voices phase 0, zone 172
-- Wiki: https://bahamut.miraheze.org/wiki/Hearing_Voices
-- Defeat three guano gnats.
-----------------------------------

local contentName = 'SimpleContentBlm0j101'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.job.blackMage.HEARING_VOICES
local questActorId = bahamut.actorId.QUEST_MASK + questId

-- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60

-- Failure restores the duty's journal phase, and Prog stays at the fight.
local retryPhase = 0
-- CALIBRATION: the pause from the last kill to the objectives line.
local settleDelaySeconds = 3
-- CALIBRATION: ends a won run whose scene never opens. An open scene is left to the player.
local winDeadlineSeconds = 60
-- CALIBRATION: centre, radius and leash delay. Video shows the exit about 5 s after the warning.
local boundary = { x = -834.1, z = -62.9 }
local boundaryRadius = 45
local leashTicks = 5
-- CALIBRATION: 8 units from the entry, past its radius-6 push circle.
local publicEject = { x = -828.540, y = 120.380, z = -51.150, rot = 3.142 }

-- Population bindings: bahamut:data/zones/western_thanalan/mobs.yaml.
local spawnIds =
{
    bahamut.battleNpcSpawn.WESTERN_THANALAN.GUANO_GNAT_1,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.GUANO_GNAT_2,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.GUANO_GNAT_3,
}

-- Retail prints the objective before the instance line, which native sends on zone-in.
local entryLines =
{
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.GUANO_GNAT_3200609, #spawnIds },
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.TIME_REMAINING,         dutyLimitMinutes,                       at = 5 },
}

local function failDuty(state, area, player, eject, left)
    -- A run already past the fight keeps its journal.
    if player:getCharVar('Quest[' .. questId .. ']Prog') == 0 then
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

-- They stand idle until one is hit, then all attack. One that drops its target is
-- sent at a participant still standing. The linking is inferred.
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

        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentBlm0j101.winSignal, elapsed)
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
