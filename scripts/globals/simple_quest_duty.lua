return function(duty)
    local contentName = duty.name
    ---@type BahamutContentScript
    local content = Instance:new({ name = contentName })

    local questId = duty.questId
    local questActorId = bahamut.actorId.QUEST_MASK + questId

    -- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
    local tickSeconds = 1.0
    local dutyLimitMinutes = 30
    local dutyLimitSeconds = dutyLimitMinutes * 60

    -- Failure restores the duty's journal phase, and Prog stays at the fight.
    local retryPhase = duty.retryPhase
    -- Eye of the Dragon footage shows the timer line about 5 s after the bind line.
    local timerLineDelaySeconds = 5
    -- Eye of the Dragon footage shows about 10 s from the last defeat to the fade.
    local settleDelaySeconds = 10
    -- CALIBRATION: a win the quest has not closed by now fails, so a lost waiter cannot hold the party.
    -- It never cuts off the player-paced scene, which keeps the noticeEvent open.
    local winDeadlineSeconds = 60
    -- CALIBRATION: centre, radius and leash delay.
    local boundary = duty.boundary
    local boundaryRadius = 45
    local leashTicks = 10
    -- CALIBRATION: the range at which an approach starts the fight.
    local engageRadius = 15
    -- CALIBRATION: about 8 units from the entry, past its radius-6 push circle.
    local publicEject = duty.eject

    local spawnIds = duty.targets

    local function failDuty(state, area, player, eject)
        -- A run already past the fight keeps its journal.
        if player:getCharVar('Quest[' .. questId .. ']Prog') == duty.battleProg then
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
            enteredAt = nil,
            timerShown = false,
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

    -- A line in every participant's log and, as video shows, an on-screen notice.
    -- The notice targets one session, so only the starter gets it.
    local function announce(area, starterPlayer, messageId, ...)
        starterPlayer:sendUserData('attention', getWorldMaster(), '', messageId, ...)
        content:sendLine(area, messageId, ...)
    end

    -- Native prints the instance line before these on zone-in.
    local function sendEntryLines(state, area, starterPlayer, elapsed)
        if state.enteredAt == nil then
            state.enteredAt = elapsed
            -- With a count above 1 the row reads "Defeat the enemy group!" and names no enemy.
            announce(area, starterPlayer, bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP,
                duty.enemyName, #spawnIds)
            content:sendLine(area, bahamut.gameMessage.BOUND_BY_DUTY)
        elseif not state.timerShown and elapsed - state.enteredAt >= timerLineDelaySeconds then
            state.timerShown = true
            announce(area, starterPlayer, bahamut.gameMessage.TIME_REMAINING, dutyLimitMinutes)
        end
    end

    local function approached(state, area, alive)
        for _, player in ipairs(content:livePlayers(area)) do
            for _, actorId in ipairs(state.targets) do
                local mob = alive[actorId]
                if mob ~= nil and bahamut.utils.hasLivePosition(mob) and
                    bahamut.utils.horizontalDistance(player.positionX, player.positionZ,
                        mob.positionX, mob.positionZ) <= engageRadius then
                    return true
                end
            end
        end

        return false
    end

    -- Engaging one target starts the whole encounter.
    local function driveEnemies(state, area, alive)
        for _, actorId in ipairs(state.targets) do
            local mob = alive[actorId]
            if state.defeated[actorId] or
                mob ~= nil and (mob:isEngaged() or mob:getHP() < mob:getMaxHP()) then
                state.engaged = true
            end
        end

        state.engaged = state.engaged or approached(state, area, alive)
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

    -- Only an unwon fight can fail on a knockout, the time limit or the leash.
    local function fight(state, area, starterPlayer, alive, elapsed)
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
                failDuty(state, area, starterPlayer, true)
                return
            end
        end

        sendEntryLines(state, area, starterPlayer, elapsed)
        content:sendReminders(state, area, elapsed)
        driveEnemies(state, area, alive)
    end

    -- The run is won from the last defeat on. The quest's event takes it from the signal.
    local function settle(state, area, starterPlayer, elapsed)
        if state.winSignalledAt ~= nil and elapsed - state.winSignalledAt >= winDeadlineSeconds and
            starterPlayer:getEventName() ~= 'noticeEvent' then
            failDuty(state, area, starterPlayer, not starterPlayer:isDead())
            return
        end

        sendEntryLines(state, area, starterPlayer, elapsed)
        if elapsed - state.defeatedAt < settleDelaySeconds then
            return
        end

        -- CALIBRATION: a starter down at the win is raised for the scene.
        if starterPlayer:isDead() then
            starterPlayer:raise()
        end

        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes[contentName].winSignal, elapsed)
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

        -- The defeats are read before any failure, so a last kill on the limit tick wins.
        if state.defeatedAt == nil then
            local alive = content:mobsById(area:getMobs())
            if content:targetsRemain(state, starterPlayer, alive) then
                fight(state, area, starterPlayer, alive, elapsed)
                return
            end

            state.defeatedAt = elapsed
        end

        settle(state, area, starterPlayer, elapsed)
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
end
