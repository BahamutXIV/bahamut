-----------------------------------
-- Content: SimpleContentPgl20002
-- Quest: The House Always Wins phase 30, zone 209
-- Wiki: https://bahamut.miraheze.org/wiki/The_House_Always_Wins
-- Singleton's errand: defeat the Toothless Gladiator.
-----------------------------------

local contentName = 'SimpleContentPgl20002'

local questId = bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitSeconds = 30 * 60

-- Calibration, not retail: the foes hold briefly after the bind line.
local engageDelaySeconds = 3
-- Calibration, not retail: the aftermath scene follows the last kill after a short pause.
local settleDelaySeconds = 2

-- Battle npc spawn ids.
local spawnRoster =
{
    { id = 209004 }, -- Toothless Gladiator
}

---@type BahamutContentScript
local content = Instance:new(
    {
        name = contentName,
        questActorId = bahamut.actorId.QUEST_MASK + questId,
        -- Failure restores the launch step's journal phase; Prog stays there too.
        retryPhase = 30,
        -- Singleton's own spawn, where the duel was entered.
        publicEject = { x = -191.980, y = 194.600, z = 181.330, rot = 1.060 },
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
        engaged = false,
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

        state.enemyIds[#state.enemyIds + 1] = npc.actorId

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
        -- A content mob never aggroes on its own, so each is sent at the player by hand.
        if elapsed >= engageDelaySeconds and not state.engaged then
            state.engaged = true
            for _, mob in ipairs(live) do
                bahamut.ally.engageTarget(mob, starterPlayer)
            end
        end

        return
    end

    -- Leaving the roster is not a kill; a win needs every enemy confirmed at zero HP.
    -- A spawn not yet applied has no actor to look up, so it cannot read as a win,
    -- while a foe felled before the first update still does.
    for _, actorId in ipairs(state.enemyIds) do
        local target = starterPlayer:getActorInInstance(actorId)
        if target == nil or target:getHP() ~= 0 then
            return
        end
    end

    state.defeatedAt = state.defeatedAt or elapsed
    if elapsed - state.defeatedAt >= settleDelaySeconds then
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentPgl20002.winSignal, elapsed)
    end
end

content.onAbort = content:failOnAbort()

return content
