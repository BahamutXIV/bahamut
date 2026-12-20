-----------------------------------
-- Content: SimpleContentGla30601
-- Quest: Thrill of the Fight phase 5, zone 209
-- Wiki: https://bahamut.miraheze.org/wiki/Thrill_of_the_Fight
-- The first Coliseum bout: defeat the Ala Mhigan bladedancer.
-----------------------------------

local contentName = 'SimpleContentGla30601'

local questId = bahamut.quest.class.gladiator.THRILL_OF_THE_FIGHT

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitSeconds = 30 * 60

-- Calibration, not retail: the foes hold briefly after the bind line.
local engageDelaySeconds = 3
-- Calibration, not retail: the aftermath scene follows the last kill after a short pause.
local settleDelaySeconds = 2

-- Battle npc spawn ids. Allies precede enemies.
local spawnRoster =
{
    { id = bahamut.battleNpcSpawn.ULDAH_209.ALA_MHIGAN_BLADEDANCER_1 }, -- Ala Mhigan Bladedancer
}

---@type BahamutContentScript
local content = Instance:new(
    {
        name = contentName,
        questActorId = bahamut.actorId.QUEST_MASK + questId,
        -- Failure restores the launch step's journal phase; Prog stays there too.
        retryPhase = 5,
        -- Yoyobina's post, where the first bout was entered.
        publicEject = { x = -186.340, y = 195.050, z = 188.810, rot = 0.000 },
    })

-- Calibration, not retail: the sibling duties' bind line.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
}

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        quest = starterPlayer:getQuest(questId),
        tickCount = 0,
        enemyIds = {},
        allyIds = {},
        enemiesSeen = false,
        engaged = {},
        defeatedAt = nil,
        winSignalledAt = nil,
    }
    content:begin(contentArea, state)

    director:addMember(starterPlayer)
    director:addMember(director)
    for _, spawn in ipairs(spawnRoster) do
        local npc = content:spawnActive(contentArea, spawn.id)
        if npc == nil then
            content:failRun(state, contentArea, starterPlayer, true)
            return
        end

        if spawn.ally then
            starterPlayer.currentParty:addMember(npc.actorId)
            state.allyIds[#state.allyIds + 1] = npc.actorId
        else
            state.enemyIds[#state.enemyIds + 1] = npc.actorId
        end

        director:addMember(npc)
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

    -- Native abandonment runs no content hook, so a run whose quest is gone closes itself.
    if not content:questHeld(state) then
        content:failRun(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    -- A knockout releases the duty. Once the win is out, the quest owns the close.
    if state.winSignalledAt == nil and starterPlayer:isDead() then
        content:failRun(state, area, starterPlayer, false)
        return
    end

    -- The limit reads only the tick count, so a knockout after the win cannot outlive it.
    if elapsed >= dutyLimitSeconds then
        content:failRun(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)

    local live = content:selectMobs(area:getMobs(), state.enemyIds)
    if #live > 0 then
        state.enemiesSeen = true
        -- A content mob never aggroes on its own, so each is sent at the player by hand.
        if elapsed >= engageDelaySeconds then
            for _, mob in ipairs(live) do
                if not state.engaged[mob.actorId] then
                    state.engaged[mob.actorId] = true
                    bahamut.ally.engageTarget(mob, starterPlayer)
                end
            end
        end

        return
    end

    -- A spawn not yet applied has never been seen, so it cannot read as a win.
    if not state.enemiesSeen then
        return
    end

    state.defeatedAt = state.defeatedAt or elapsed
    if elapsed - state.defeatedAt >= settleDelaySeconds then
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentGla30601.winSignal, elapsed)
    end
end

content.onAbort = content:failOnAbort()

return content
