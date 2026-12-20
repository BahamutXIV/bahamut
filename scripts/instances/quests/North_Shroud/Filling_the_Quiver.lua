-----------------------------------
-- Content: SimpleContentArc20001
-- Quest: Filling the Quiver phase 20, zone 152
-- Wiki: https://bahamut.miraheze.org/wiki/Filling_the_Quiver
-- Keelty's rendezvous at Fallgourd: drive off the five yarzon invaders.
-----------------------------------

local contentName = 'SimpleContentArc20001'

local questId = bahamut.quest.class.archer.FILLING_THE_QUIVER

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitSeconds = 30 * 60

-- Calibration, not retail: each wave holds briefly before it is sent in.
local engageDelaySeconds = 3
-- Calibration, not retail: the aftermath follows a short pause.
local settleDelaySeconds = 2
-- Calibration, not retail: a wave never seen standing this long after its spawn was killed at once.
local unseenGraceSeconds = 5

---@type BahamutContentScript
local content = Instance:new(
    {
        name = contentName,
        questActorId = bahamut.actorId.QUEST_MASK + questId,
        -- Failure restores the battle's journal phase; Prog stays at that step.
        retryPhase = 20,
        -- The Fallgourd entry, where the battle was entered.
        publicEject = { x = -1356.240, y = 31.527, z = -2104.540, rot = 0.000 },
    })

-- Battle npc ids from the zone spawn catalog, all in one wave.
local waves =
{
    {
        bahamut.battleNpcSpawn.NORTH_SHROUD.YARZON_INVADER_1,
        bahamut.battleNpcSpawn.NORTH_SHROUD.YARZON_INVADER_2,
        bahamut.battleNpcSpawn.NORTH_SHROUD.YARZON_INVADER_3,
        bahamut.battleNpcSpawn.NORTH_SHROUD.YARZON_INVADER_4,
        bahamut.battleNpcSpawn.NORTH_SHROUD.YARZON_INVADER_5,
    },
}

-- Calibration, not retail: the sibling duties' bind line, then one objective line per enemy kind.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.YARZON_INVADER, 5 },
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

    content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentArc20001.winSignal, elapsed)
end

content.onAbort = content:failOnAbort()

return content
