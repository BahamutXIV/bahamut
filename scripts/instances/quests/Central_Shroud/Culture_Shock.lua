-----------------------------------
-- Content: SimpleContentLnc30001
-- Quest: Culture Shock phase 30, zone 150
-- Wiki: https://bahamut.miraheze.org/wiki/Culture_Shock
-- The Ul'dahn caravan's rendezvous: five woodsent pterocs, then two woodsent does.
-----------------------------------

local contentName = 'SimpleContentLnc30001'

local questId = bahamut.quest.class.lancer.CULTURE_SHOCK

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitSeconds = 30 * 60

-- Calibration, not retail: each wave holds briefly before it is sent in.
local engageDelaySeconds = 3
-- Calibration, not retail: the next wave or the aftermath follows a short pause.
local settleDelaySeconds = 2
-- Calibration, not retail: a wave never seen standing this long after its spawn was killed at once.
local unseenGraceSeconds = 5

---@type BahamutContentScript
local content = Instance:new(
    {
        name = contentName,
        questActorId = bahamut.actorId.QUEST_MASK + questId,
        -- Failure restores the caravan's journal phase; Prog stays at that step.
        retryPhase = 30,
        -- The caravan trigger, where the defense was entered.
        publicEject = { x = 379.700, y = 6.188, z = -14.300, rot = 0.000 },
    })

-- Battle npc ids from the zone spawn catalog. Each wave is sent in once the
-- one before it is down.
local waves =
{
    {
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.WOODSENT_PTEROC_1,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.WOODSENT_PTEROC_2,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.WOODSENT_PTEROC_3,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.WOODSENT_PTEROC_4,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.WOODSENT_PTEROC_5,
    },
    {
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.WOODSENT_DOE_1,
        bahamut.battleNpcSpawn.CENTRAL_SHROUD.WOODSENT_DOE_2,
    },
}

-- Calibration, not retail: the sibling duties' bind line, then one objective line per enemy kind.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.WOODSENT_PTEROC, 5 },
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.WOODSENT_DOE,    2 },
}

function content.onCreate(starterPlayer, contentArea, director)
    -- { done, tickCount, wave, waveStartedAt, clearedAt, members, winSignalledAt, quest }
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,
        wave = 0,
        waveStartedAt = 0,
        clearedAt = nil,
        members = {},
        winSignalledAt = nil,
        quest = starterPlayer:getQuest(questId),
    }
    content:begin(contentArea, state)

    local enemies = content:spawnWave(state, contentArea, waves, 1, 0)
    if enemies == nil then
        content:failRun(state, contentArea, starterPlayer, true)
        return
    end

    director:addMember(starterPlayer)
    director:addMember(director)

    for _, enemy in ipairs(enemies) do
        director:addMember(enemy)
    end

    director:startContentGroup()
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local state = content:runOf(area)
    if state and state.done then return end

    if content:closeIfOwnerGone(starterPlayer, area) then
        return
    end

    -- Native abandonment runs no content hook, and the quest's waiter no longer takes the
    -- win, so a run whose quest is gone closes itself.
    if not content:questHeld(state) then
        content:failRun(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    -- A retail knockout releases the duty. Once the win is out, the quest owns the close.
    if state.winSignalledAt == nil and starterPlayer:isDead() then
        content:failRun(state, area, starterPlayer, false)
        return
    end

    -- The limit reads only the tick count: area:getPlayers() skips a dead player, so a
    -- roster check would let a knockout after the win outlive it.
    if elapsed >= dutyLimitSeconds then
        content:failRun(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)

    local present = content:presentMembers(state, area:getMobs())
    if #present > 0 then
        content:engageWave(state, area, present, elapsed, engageDelaySeconds)
        return
    end

    if not content:waveDefeated(state, elapsed, unseenGraceSeconds) then
        return
    end

    state.clearedAt = state.clearedAt or elapsed
    if elapsed - state.clearedAt < settleDelaySeconds then
        return
    end

    if state.wave < #waves then
        if not content:sendNextWave(state, area, waves, elapsed) then
            content:failRun(state, area, starterPlayer, true)
        end

        return
    end

    content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentLnc30001.winSignal, elapsed)
end

content.onAbort = content:failOnAbort()

return content
