-----------------------------------
-- Content: SimpleContentCom0u401
-- Quest: Arms Race phase 0, zone 171
-- Wiki: https://bahamut.miraheze.org/wiki/Arms_Race
-- Defeat five imperials in three waves at the field entry (OxWLJFjNA60, C6-kt73egKo, hkwENyuh5KQ).
-----------------------------------

local contentName = 'SimpleContentCom0u401'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.grandCompany.immortalFlames.ARMS_RACE

-- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
local boundaryRadius = 45

-- Past the entry's radius-6 push circle, so a failed run is not re-entered at once.
-- y is the zone navmesh ground height.
local failEject = { x = 1152.500, y = 312.871, z = -940.160, rot = 3.142 }

-- Population bindings: bahamut:data/zones/eastern_thanalan/mobs.yaml.
-- leader names the wave's engage and defeat lines; a group wave uses the
-- "'s group" rows, a single wave the "is engaged" row and a named objective.
local waves =
{
    {
        spawns = { bahamut.battleNpcSpawn.EASTERN_THANALAN.IMPERIAL_FUNDITOR_1, bahamut.battleNpcSpawn.EASTERN_THANALAN.IMPERIAL_BESTIARIUS_1 },
        leader = bahamut.displayName.IMPERIAL_BESTIARIUS_3280017,
        group = true,
    },
    {
        spawns = { bahamut.battleNpcSpawn.EASTERN_THANALAN.IMPERIAL_TRIARIUS_1, bahamut.battleNpcSpawn.EASTERN_THANALAN.IMPERIAL_SPECULATOR_1 },
        leader = bahamut.displayName.IMPERIAL_TRIARIUS_3280019,
        group = true,
    },
    {
        spawns = { bahamut.battleNpcSpawn.EASTERN_THANALAN.IMPERIAL_VELES_1 },
        leader = bahamut.displayName.IMPERIAL_VELES_3280022,
        group = false,
    },
}

local function spawnWave(state, area, director)
    state.seen = {}
    state.engagedSaid = false
    state.defeatedSaid = false
    return content:spawnTargets(state, area, director, waves[state.wave].spawns)
end

-- The log order is bound -> objective -> timer (OxWLJFjNA60 3:02-3:10).
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, waves[1].leader, waves[1].group and #waves[1].spawns or 1 },
    { bahamut.gameMessage.TIME_REMAINING,         dutyLimitMinutes },
}

-- 'The imperial bestiarius's group has been engaged.' / 'The imperial veles is engaged.'
local function sayEngaged(state, area)
    if state.engagedSaid then
        return
    end

    state.engagedSaid = true
    local wave = waves[state.wave]
    area:sendGameMessageLocalizedDisplayName(
        getWorldMaster().actorId, wave.group and bahamut.gameMessage.MOB_GROUP_ENGAGED or bahamut.gameMessage.MOB_ENGAGED,
        bahamut.messageType.SYSTEM, wave.leader)
end

-- A group wave closes with "'s party is defeated." and the next objective; the
-- last wave goes straight to the objectives-complete toast (hkwENyuh5KQ 2:56-3:06).
local function sayDefeated(state, area)
    if state.defeatedSaid then
        return
    end

    state.defeatedSaid = true
    local wave = waves[state.wave]
    if wave.group then
        area:sendGameMessageLocalizedDisplayName(
            getWorldMaster().actorId, bahamut.gameMessage.MOB_GROUP_DEFEATED, bahamut.messageType.SYSTEM, wave.leader)
    end

    if state.wave < #waves then
        content:sendWaveObjective(area, waves[state.wave + 1])
    end
end

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        questRun = starterPlayer:getQuest(questId),
        done = false,
        ticks = 0,
        wave = 1,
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
    -- Writes need this hook's fresh handle; a cached handle silently loses them.
    -- The retained questRun handle checks only the entering run's identity.
    local activeQuest = starterPlayer:getQuest(questId)
    if state.questRun == nil or not state.questRun:isValid() or activeQuest == nil or
        starterPlayer:getCharVar('Quest[' .. questId .. ']Prog') ~= 10 then
        content:finishRun(state, area, starterPlayer, failEject)
        return
    end

    -- Calibration, not retail: a knockout releases the duty in place.
    if starterPlayer:isDead() then
        content:finishRun(state, area, starterPlayer, nil)
        return
    end

    local pos = starterPlayer:getPos()
    if elapsed >= dutyLimitSeconds or
        (pos[0] - bahamut.companyFieldPosts.armsRace.x) ^ 2 + (pos[2] - bahamut.companyFieldPosts.armsRace.z) ^ 2 > boundaryRadius ^ 2 then
        content:finishRun(state, area, starterPlayer, failEject)
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)
    content:sendReminders(state, area, elapsed)

    local alive = content:mobsById(area:getMobs())

    local remaining = false
    for _, actorId in ipairs(state.targets) do
        if not state.defeated[actorId] then
            local mob = alive[actorId]
            if mob then
                if not state.seen[actorId] then
                    state.seen[actorId] = true
                    bahamut.ally.engageTarget(mob, starterPlayer)
                    sayEngaged(state, area)
                end

                remaining = true
            else
                -- Resolve after the queued spawn; its provisional handle does not survive publication.
                local target = starterPlayer:getActorInInstance(actorId)
                if target and target:getHP() == 0 then
                    -- A kill before the first tick also counts, while removal alone does not.
                    state.defeated[actorId] = true
                else
                    remaining = true
                end
            end
        end
    end

    if remaining then return end

    sayDefeated(state, area)
    if state.wave < #waves then
        state.wave = state.wave + 1
        if not spawnWave(state, area, area:getContentDirector()) then
            content:finishRun(state, area, starterPlayer, failEject)
        end

        return
    end

    -- Toast, journal, unbind (OxWLJFjNA60 4:25).
    attentionMessage(starterPlayer, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, questId)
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

    content:finishRun(state, area, starterPlayer, bahamut.companyFieldPosts.armsRace)
end

function content.onAbort(player, area)
    local state = content:runOf(area)
    if state == nil or state.done then return end

    if not content:closeIfOwnerGone(player, area) then
        content:finishRun(state, area, player, failEject)
    end
end

return content
