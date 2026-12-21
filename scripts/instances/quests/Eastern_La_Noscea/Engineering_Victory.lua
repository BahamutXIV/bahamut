-----------------------------------
-- Content: SimpleContentCom0l401
-- Quest: Engineering Victory phase 0, zone 130
-- Wiki: https://bahamut.miraheze.org/wiki/Engineering_Victory
-- Defeat five imperials in three waves at the canyon neck (bT5iqBUgjuI, BgDBvne06_s, ku0GMNMwvhs).
-----------------------------------

local contentName = 'SimpleContentCom0l401'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.grandCompany.maelstrom.ENGINEERING_VICTORY

-- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
-- 'There are 30 minutes remaining.' follows the objective by about 8 s
-- (bT5iqBUgjuI 4:48.75-4:56.75, BgDBvne06_s 3:02-3:10).
local timerLineSeconds = 8
-- Calibration, not retail: wide enough to hold the hollow the waves stand in.
local boundaryRadius = 70
-- The first win line follows the last kill by 3.5-8.5 s (ku0GMNMwvhs 4:01.5-4:05.0, BgDBvne06_s 4:42.0-4:47.5,
-- bT5iqBUgjuI 6:38.0-6:46.0, x0Ws90msjRU 10:51.0-10:59.5). The delay within that range.
local winDelaySeconds = 6

-- Past the entry's radius-6 push circle, so a failed run is not re-entered at once. y is the
-- zone navmesh ground height.
local failEject = { x = 983.920, y = 64.329, z = -1554.650, rot = 3.142 }

-- Population bindings: bahamut:data/zones/eastern_la_noscea/mobs.yaml.
-- leader and group feed the wave's 51003 objective.
local waves =
{
    {
        spawns = { bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA.IMPERIAL_FUNDITOR_1, bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA.IMPERIAL_BESTIARIUS_1 },
        leader = bahamut.displayName.IMPERIAL_BESTIARIUS_3280017,
        group = true,
    },
    {
        spawns = { bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA.IMPERIAL_TRIARIUS_1, bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA.IMPERIAL_SPECULATOR_1 },
        leader = bahamut.displayName.IMPERIAL_TRIARIUS_3280019,
        group = true,
    },
    {
        spawns = { bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA.IMPERIAL_VELES_1 },
        leader = bahamut.displayName.IMPERIAL_VELES_3280022,
        group = false,
    },
}

local function spawnWave(state, area, director)
    state.pulled = {}
    return content:spawnTargets(state, area, director, waves[state.wave].spawns)
end

-- The log order is objective -> bound -> timer (bT5iqBUgjuI 4:49-4:56, BgDBvne06_s 3:03-3:10).
local entryLines =
{
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, waves[1].leader,  waves[1].group and #waves[1].spawns or 1 },
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.TIME_REMAINING,         dutyLimitMinutes, at = timerLineSeconds },
}

-- Retail waves stand idle until attacked (BgDBvne06_s 3:16-3:26), and a hit mob fights back natively.
-- The engine's own link stops past a 10-level gap, so an engaged member pulls its idle partners onto
-- the starter once. Whether a retail partner joined unprompted is not shown.
local function pullWavePartners(state, starterPlayer, alive)
    local engaged = false
    for _, actorId in ipairs(state.targets) do
        local mob = alive[actorId]
        if mob and mob:isEngaged() then
            engaged = true
            break
        end
    end

    if not engaged then return end

    for _, actorId in ipairs(state.targets) do
        local mob = alive[actorId]
        if mob and not state.pulled[actorId] and not mob:isEngaged() then
            state.pulled[actorId] = true
            bahamut.ally.engageTarget(mob, starterPlayer)
        end
    end
end

-- The retained questRun handle checks only the entering run's identity.
local function isEnteringRun(state, player, activeQuest)
    return state.questRun ~= nil and state.questRun:isValid() and activeQuest ~= nil and
        player:getCharVar('Quest[' .. questId .. ']Prog') == 10
end

-- Journal -> transceiver -> objectives complete holds in all four runs. The unbind leads in
-- BgDBvne06_s 4:47 and x0Ws90msjRU 10:59 and trails in ku0GMNMwvhs 4:05 and bT5iqBUgjuI 6:46.
-- The 2011-12 run's leading unbind.
local function winDuty(state, area, player, activeQuest)
    state.done = true
    content:sendLine(area, bahamut.gameMessage.UNBOUND_FROM_DUTY)
    local result = activeQuest:transition(
        {
            milestone = 'battle:won',
            prog = { from = 10, to = 20 },
            journal = { phase = 1 },
            cause = 'immediate',
        })
    if result == 'applied' then
        activeQuest:updateENpcs()
    end

    -- A refused grant still leaves Prog 20, and Guincum re-grants the transceiver.
    if result == 'applied' or result == 'alreadyApplied' then
        bahamut.questItems.giveKeyItem(player, bahamut.item.MAGITEK_TRANSCEIVER)
    end

    attentionMessage(player, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, questId)
    area:contentFinished()
    -- Retail leaves the winner at the kill spot (BgDBvne06_s 4:57). The private copy still has to be left.
    local pos = player:getPos()
    getWorldManager():warpToPublicArea(player, pos[0], pos[1], pos[2], pos[3])
end

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        questRun = starterPlayer:getQuest(questId),
        done = false,
        ticks = 0,
        wave = 1,
        wonAt = nil,
    }
    content:begin(contentArea, state)
    director:addMember(starterPlayer)
    director:addMember(director)
    if not spawnWave(state, contentArea, director) then
        content:finishRun(state, contentArea, starterPlayer, nil)
        return
    end

    director:startContentGroup()
end

function content.onUpdate(starterPlayer, area)
    if area == nil then return end

    local state = content:runOf(area)
    -- An area without a run must not release a newer duty's party or HP lock.
    if state and state.done then return end

    if content:closeIfOwnerGone(starterPlayer, area) then return end

    state.ticks = state.ticks + 1
    local elapsed = state.ticks * tickSeconds
    -- Writes need this hook's fresh handle. A cached handle silently loses them.
    local activeQuest = starterPlayer:getQuest(questId)
    if not isEnteringRun(state, starterPlayer, activeQuest) then
        content:finishRun(state, area, starterPlayer, failEject)
        return
    end

    -- The fight is won, so the hold only paces the lines and no failure applies.
    if state.wonAt then
        if elapsed - state.wonAt >= winDelaySeconds then
            winDuty(state, area, starterPlayer, activeQuest)
        end

        return
    end

    -- Calibration, not retail: a knockout releases the duty in place.
    if starterPlayer:isDead() then
        content:finishRun(state, area, starterPlayer, nil)
        return
    end

    local pos = starterPlayer:getPos()
    if elapsed >= dutyLimitSeconds or
        (pos[0] - bahamut.companyFieldPosts.engineeringVictory.x) ^ 2 + (pos[2] - bahamut.companyFieldPosts.engineeringVictory.z) ^ 2 > boundaryRadius ^ 2 then
        content:finishRun(state, area, starterPlayer, failEject)
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)
    content:sendReminders(state, area, elapsed)

    local alive = content:mobsById(area:getMobs())

    if content:targetsRemain(state, starterPlayer, alive) then
        pullWavePartners(state, starterPlayer, alive)
        return
    end

    -- The last kill goes straight to the next objective, with no engage or defeated line
    -- (bT5iqBUgjuI 5:35-6:41, BgDBvne06_s 3:57-4:48). Only the 1.18 runs show them.
    if state.wave < #waves then
        state.wave = state.wave + 1
        content:sendWaveObjective(area, waves[state.wave])
        if not spawnWave(state, area, area:getContentDirector()) then
            content:finishRun(state, area, starterPlayer, failEject)
        end

        return
    end

    state.wonAt = elapsed
end

function content.onAbort(player, area)
    local state = content:runOf(area)
    if state == nil or state.done then return end

    if not content:closeIfOwnerGone(player, area) then
        -- An abort during the hold keeps the won fight.
        local activeQuest = player:getQuest(questId)
        if state.wonAt and isEnteringRun(state, player, activeQuest) then
            winDuty(state, area, player, activeQuest)
        else
            content:finishRun(state, area, player, failEject)
        end
    end
end

return content
