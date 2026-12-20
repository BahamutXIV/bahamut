-----------------------------------
-- Content: SimpleContentPgl30601
-- Quest: Two Sides to Every Chip phase 40, zone 172
-- Wiki: https://bahamut.miraheze.org/wiki/Two_Sides_to_Every_Chip
-- The Silver Bazaar ambush: defeat the two almstakers beside Hurrey.
-----------------------------------

local contentName = 'SimpleContentPgl30601'

local questId = bahamut.quest.class.pugilist.TWO_SIDES_TO_EVERY_CHIP

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitSeconds = 30 * 60

-- Calibration, not retail: the foes hold briefly after the bind line.
local engageDelaySeconds = 3
-- Calibration, not retail: the aftermath scene follows the last kill after a short pause.
local settleDelaySeconds = 2
-- Calibration, not retail: how far the ally looks for a foe to strike.
local allyReachYalms = 30

-- Battle npc spawn ids. Allies precede enemies.
local spawnRoster =
{
    { id = bahamut.battleNpcSpawn.WESTERN_THANALAN.HURREY_1,           ally = true }, -- Hurrey
    { id = bahamut.battleNpcSpawn.WESTERN_THANALAN.OSSUARY_ALMSTAKER_1 },             -- Ossuary Almstaker
    { id = bahamut.battleNpcSpawn.WESTERN_THANALAN.OSSUARY_ALMSTAKER_2 },             -- Ossuary Almstaker
}

---@type BahamutContentScript
local content = Instance:new(
    {
        name = contentName,
        questActorId = bahamut.actorId.QUEST_MASK + questId,
        -- Failure restores the launch step's journal phase; Prog stays there too.
        retryPhase = 40,
        -- The Silver Bazaar trigger, where the ambush was entered.
        publicEject = { x = -1387.260, y = 56.000, z = 304.200, rot = 0.000 },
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

-- Enmity does not decay, so an ally is sent again only when idle.
local function sendAlliesToNearest(state, allies, live)
    local listed = {}
    for _, actorId in ipairs(state.allyIds) do
        listed[actorId] = true
    end

    for i = 1, #allies do
        local ally = allies[i]
        if ally ~= nil and listed[ally.actorId] and not ally:isEngaged() and bahamut.utils.hasLivePosition(ally) then
            local nearest = nil
            local nearestDistance = allyReachYalms
            for _, mob in ipairs(live) do
                if bahamut.utils.hasLivePosition(mob) then
                    local distance = bahamut.utils.horizontalDistance(mob.positionX, mob.positionZ, ally.positionX, ally.positionZ)
                    if distance <= nearestDistance then
                        nearest = mob
                        nearestDistance = distance
                    end
                end
            end

            if nearest ~= nil then
                bahamut.ally.engageTarget(ally, nearest)
            end
        end
    end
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

            sendAlliesToNearest(state, area:getAllies(), live)
        end

        return
    end

    -- A spawn not yet applied has never been seen, so it cannot read as a win.
    if not state.enemiesSeen then
        return
    end

    state.defeatedAt = state.defeatedAt or elapsed
    if elapsed - state.defeatedAt >= settleDelaySeconds then
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentPgl30601.winSignal, elapsed)
    end
end

content.onAbort = content:failOnAbort()

return content
