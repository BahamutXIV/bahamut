-----------------------------------
-- Content: SimpleContentCom0g401
-- Quest: The Mail Must Get Through phase 0, zone 152
-- Wiki: https://bahamut.miraheze.org/wiki/The_Mail_Must_Get_Through
-- Defeat five imperials in three waves at the field entry (yryB7DxHg48, gLFUoKLFnHw, kWMChOD5xjk).
-----------------------------------

local contentName = 'SimpleContentCom0g401'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.grandCompany.twinAdder.THE_MAIL_MUST_GET_THROUGH

-- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
-- 'There are 30 minutes remaining.' follows the objective by about 6 s
-- (yryB7DxHg48 2:03-2:10, gLFUoKLFnHw 4:05-4:11, kWMChOD5xjk 1:11-1:17).
local timerLineSeconds = 6
local boundaryRadius = 45

-- Past the entry's radius-6 push circle, so a failed run is not re-entered at once.
-- y is the zone navmesh ground height.
local failEject = { x = -636.610, y = 20.557, z = -2019.650, rot = 3.142 }

-- Population bindings: bahamut:data/zones/north_shroud/mobs.yaml.
-- leader and group feed the wave's 51003 objective.
local waves =
{
    {
        spawns = { bahamut.battleNpcSpawn.NORTH_SHROUD.IMPERIAL_FUNDITOR_1, bahamut.battleNpcSpawn.NORTH_SHROUD.IMPERIAL_BESTIARIUS_1 },
        leader = bahamut.displayName.IMPERIAL_BESTIARIUS_3280017,
        group = true,
    },
    {
        spawns = { bahamut.battleNpcSpawn.NORTH_SHROUD.IMPERIAL_TRIARIUS_1, bahamut.battleNpcSpawn.NORTH_SHROUD.IMPERIAL_SPECULATOR_1 },
        leader = bahamut.displayName.IMPERIAL_TRIARIUS_3280019,
        group = true,
    },
    {
        spawns = { bahamut.battleNpcSpawn.NORTH_SHROUD.IMPERIAL_VELES_1 },
        leader = bahamut.displayName.IMPERIAL_VELES_3280022,
        group = false,
    },
}

local function spawnWave(state, area, director)
    state.seen = {}
    return content:spawnTargets(state, area, director, waves[state.wave].spawns)
end

-- The log order is objective -> bound -> timer (yryB7DxHg48 2:03-2:13, gLFUoKLFnHw 4:05-4:11).
local entryLines =
{
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, waves[1].leader,  waves[1].group and #waves[1].spawns or 1 },
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.TIME_REMAINING,         dutyLimitMinutes, at = timerLineSeconds },
}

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
        (pos[0] - bahamut.companyFieldPosts.mailMustGetThrough.x) ^ 2 + (pos[2] - bahamut.companyFieldPosts.mailMustGetThrough.z) ^ 2 > boundaryRadius ^ 2 then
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

    -- The last kill goes straight to the next objective, with no engage or defeated line
    -- (yryB7DxHg48 2:40, 3:00); only the older-patch kWMChOD5xjk shows them.
    if state.wave < #waves then
        state.wave = state.wave + 1
        content:sendWaveObjective(area, waves[state.wave])
        if not spawnWave(state, area, area:getContentDirector()) then
            content:finishRun(state, area, starterPlayer, failEject)
        end

        return
    end

    -- Letter, toast, journal, unbind (yryB7DxHg48 3:20-3:22).
    -- A refused letter still advances: Fulke re-grants it at Prog 20 without another fight.
    bahamut.questItems.giveKeyItem(starterPlayer, bahamut.item.IMPERIAL_LETTER)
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

    content:finishRun(state, area, starterPlayer, bahamut.companyFieldPosts.mailMustGetThrough)
end

function content.onAbort(player, area)
    local state = content:runOf(area)
    if state == nil or state.done then return end

    if not content:closeIfOwnerGone(player, area) then
        content:finishRun(state, area, player, failEject)
    end
end

return content
