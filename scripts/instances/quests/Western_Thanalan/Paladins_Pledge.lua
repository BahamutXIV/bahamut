-----------------------------------
-- Content: SimpleContentPld0j101
-- Quest: Paladin's Pledge phase 1, zone 172
-- Wiki: https://bahamut.miraheze.org/wiki/Paladin's_Pledge
-- Defeat the wandering mage, wisp, soldier and bogy.
-----------------------------------

local contentName = 'SimpleContentPld0j101'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.job.paladin.PALADINS_PLEDGE
local questActorId = bahamut.actorId.QUEST_MASK + questId

-- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60

-- Failure restores the duty's journal phase, and Prog stays at the fight.
local retryPhase = 1
-- CALIBRATION: how long after the bind line the timer line follows.
local timerLineDelaySeconds = 5
-- CALIBRATION: video shows 7 to 9 s from the last defeat to the objectives line.
local objectiveDelaySeconds = 8
-- CALIBRATION: a win the quest has not closed by now fails, so a lost waiter cannot hold the party.
-- The scene is paced by the player, so this is far longer than the waits.
local winDeadlineSeconds = 600
-- The centre is battle marker 11224002. CALIBRATION: the radius and the leash delay.
local boundary = { x = -1800.8, z = 0.82 }
local boundaryRadius = 45
local leashTicks = 10
-- CALIBRATION: past the entry's radius-6 push circle, so a failed run is not re-entered at once.
local publicEject = { x = -1790.8, y = 72.000, z = 0.82, rot = -1.571 }

-- Population bindings: bahamut:data/zones/western_thanalan/mobs.yaml.
local spawnIds =
{
    bahamut.battleNpcSpawn.WESTERN_THANALAN.WANDERING_MAGE_1,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.WANDERING_WISP_1,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.WANDERING_SOLDIER_1,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.WANDERING_BOGY_1,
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

-- Captured order: the toast, then its log line.
local function toast(player, messageId, ...)
    player:sendUserData('attention', getWorldMaster(), '', messageId, ...)
end

-- A line in every log, also on screen for the starter. The area's player handles cannot show a notice.
local function announce(area, starterPlayer, messageId, ...)
    toast(starterPlayer, messageId, ...)
    content:sendLine(area, messageId, ...)
end

local function toastLine(player, messageId, ...)
    toast(player, messageId, ...)
    player:sendGameMessage(getWorldMaster(), messageId, bahamut.messageType.SYSTEM, ...)
end

local function sendEntryLines(state, area, starterPlayer, elapsed)
    if state.enteredAt == nil then
        state.enteredAt = elapsed
        -- With a count above 1 the row reads "Defeat the enemy group!" and names no enemy.
        announce(area, starterPlayer, bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP,
            bahamut.displayName.WANDERING_MAGE, #spawnIds)
        content:sendLine(area, bahamut.gameMessage.BOUND_BY_DUTY)
    elseif not state.timerShown and elapsed - state.enteredAt >= timerLineDelaySeconds then
        state.timerShown = true
        announce(area, starterPlayer, bahamut.gameMessage.TIME_REMAINING, dutyLimitMinutes)
    end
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

-- Only an unwon fight can fail on a knockout, the time limit or the leash.
local function fight(state, area, starterPlayer, alive, elapsed)
    -- A downed starter fails only when no participant is left standing.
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
    if state.winSignalledAt ~= nil and elapsed - state.winSignalledAt >= winDeadlineSeconds then
        failDuty(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    -- A starter down at the win is raised for the scene.
    if starterPlayer:isDead() then
        starterPlayer:raise()
    end

    if elapsed - state.defeatedAt < objectiveDelaySeconds then
        return
    end

    if state.winSignalledAt == nil then
        toastLine(starterPlayer, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, questId)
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
        -- Retail shows the ashes and the quest keeps none.
        toastLine(starterPlayer, bahamut.gameMessage.OBTAIN_ITEM, bahamut.item.ASHES_OF_THE_FALLEN, #spawnIds)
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
