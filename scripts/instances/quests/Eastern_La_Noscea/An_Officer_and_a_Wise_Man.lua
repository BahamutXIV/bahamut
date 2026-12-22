-----------------------------------
-- Content: SimpleContentCom0l501
-- Quest: An Officer and a Wise Man phase 0, zone 130
-- Wiki: https://bahamut.miraheze.org/wiki/An_Officer_and_a_Wise_Man
-- Defeat four level 23 unruly raiders in the hollow east of the post (Rh8A4LBYxls 3:07,
-- Qx_ulIIe0fc 2:06-2:30, T_8Y5RaN0e0 1:00-1:18, EcZv51kLEUw 2:27-2:50).
-----------------------------------

local contentName = 'SimpleContentCom0l501'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN

-- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
-- 'There are 30 minutes remaining.' follows the objective by 6-8 s (Rh8A4LBYxls 3:03-3:10,
-- Qx_ulIIe0fc 1:43-1:49, wrGh7292CAo 13:28-13:34, EcZv51kLEUw 1:58-2:06, T_8Y5RaN0e0 0:24-0:30).
-- 6 s within that range.
local timerLineSeconds = 6
-- Calibration, not retail: the ring around the post holds the raiders' hollow.
local boundaryRadius = 45
-- The clearing fades in after the last kill by about 7.5 s (Rh8A4LBYxls 3:29), 5.5 s (Qx_ulIIe0fc 2:30),
-- 6.25-8.75 s (EcZv51kLEUw 2:50) and 8.5 s (T_8Y5RaN0e0 1:17.5); wrGh7292CAo's partner kills hide its last.
-- The delay within that range.
local winDelaySeconds = 7

-- East of the post past its radius-6 push circle, since south of it is cliff.
local failEject = { x = 681.000, y = 49.570, z = -606.000, rot = -1.571 }

-- Population bindings: bahamut:data/zones/eastern_la_noscea/mobs.yaml.
local spawnIds =
{
    bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA.UNRULY_RAIDER_1,
    bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA.UNRULY_RAIDER_2,
    bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA.UNRULY_RAIDER_3,
    bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA.UNRULY_RAIDER_4,
}

-- Retail pays flat per-kill EXP (Qx_ulIIe0fc 4 x 18, T_8Y5RaN0e0 4 x 81), so the native link and its
-- EXP bonus stay off and the script pulls the group instead.
local function spawnTargets(state, area, director)
    state.targets = {}
    state.pulled = {}
    state.defeated = {}
    for _, spawnId in ipairs(spawnIds) do
        local mob = content:spawnActive(area, spawnId)
        if mob == nil then
            return false
        end

        state.targets[#state.targets + 1] = mob.actorId
        mob:setMobMod(bahamut.mobModifier.NO_LINK, 1)
        director:addMember(mob)
    end

    return true
end

-- Retail logs objective -> bound in 4 of 5 runs (Rh8A4LBYxls 3:03, Qx_ulIIe0fc 1:43, EcZv51kLEUw 1:58,
-- T_8Y5RaN0e0 0:24), after the native 'You have entered an instance.'. No engage, wave or defeated-group
-- line follows. worldMaster row 51003 renders 'Defeat the enemy group!' unless $E8(2) == 1
-- (xivl-client-data:manifests/tables.json worldMaster.csv row 51003).
local entryLines =
{
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.UNRULY_RAIDER, #spawnIds },
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.TIME_REMAINING,         dutyLimitMinutes,                  at = timerLineSeconds },
}

-- Retail raiders idle at their spawn range, then the group engages as one (Rh8A4LBYxls 3:07,
-- EcZv51kLEUw 2:04-2:21, T_8Y5RaN0e0 0:28-0:39). EcZv51kLEUw spreads them farther up the valley than
-- Rh8A4LBYxls's row. The aggro radius is not observed, so the group waits for a hit and an engaged
-- member pulls its idle partners onto the starter once.
local function pullGroupPartners(state, starterPlayer, alive)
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

-- Retail logs the journal line after the clearing load in 5 of 5 runs and the unbind after it in 4 of 5
-- (Rh8A4LBYxls 3:36 the exception). Bahamut prints both before the load. The same-zone private warp appends 'You
-- have entered an instance.' natively. No run plays a scene at the win load. The cut owner page infers that
-- processEvent_010's COM0l110 was authored for Com0l1
-- (xivl-decomp:docs/resource/grand-company-cut-preview-owners.md, Interpretation and limits). Gap: retail
-- carries the party into the clearing (Qx_ulIIe0fc 2:38, wrGh7292CAo 13:59); only the starter warps.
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

    area:contentFinished()
    if result == 'applied' then
        getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', bahamut.officerClearing.privateAreaType,
            bahamut.officerClearing.landing.x, bahamut.officerClearing.landing.y, bahamut.officerClearing.landing.z, bahamut.officerClearing.landing.rot)
    else
        getWorldManager():warpToPublicArea(player, failEject.x, failEject.y, failEject.z, failEject.rot)
    end
end

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        questRun = starterPlayer:getQuest(questId),
        done = false,
        ticks = 0,
        wonAt = nil,
    }
    content:begin(contentArea, state)
    director:addMember(starterPlayer)
    director:addMember(director)
    if not spawnTargets(state, contentArea, director) then
        content:finishRun(state, contentArea, starterPlayer)
        return
    end

    director:startContentGroup()
end

function content.onUpdate(starterPlayer, area)
    if area == nil then return end

    local state = content:runOf(area)
    -- An area without a run must not release a newer duty's party or HP lock.
    if state == nil then
        if starterPlayer:getPrivateArea() == nil then
            area:contentFinished()
        end

        return
    end

    if state.done then return end

    if content:closeIfOwnerGone(starterPlayer, area) then return end

    state.ticks = state.ticks + 1
    local elapsed = state.ticks * tickSeconds
    -- Writes need this hook's fresh handle. A cached handle silently loses them.
    local activeQuest = starterPlayer:getQuest(questId)
    if not isEnteringRun(state, starterPlayer, activeQuest) then
        content:finishRun(state, area, starterPlayer, failEject)
        return
    end

    -- The fight is won, so the hold only paces the load and no failure applies. A logout during the
    -- hold drops the content area at login, so the win is lost and the post asks again.
    if state.wonAt then
        if elapsed - state.wonAt >= winDelaySeconds then
            winDuty(state, area, starterPlayer, activeQuest)
        end

        return
    end

    -- Calibration, not retail: a knockout releases the duty in place.
    if starterPlayer:isDead() then
        content:finishRun(state, area, starterPlayer)
        return
    end

    local pos = starterPlayer:getPos()
    if elapsed >= dutyLimitSeconds or
        (pos[0] - bahamut.officerClearing.post.x) ^ 2 + (pos[2] - bahamut.officerClearing.post.z) ^ 2 > boundaryRadius ^ 2 then
        content:finishRun(state, area, starterPlayer, failEject)
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)
    content:sendReminders(state, area, elapsed)

    local alive = content:mobsById(area:getMobs())
    local remaining = content:targetsRemain(state, starterPlayer, alive)

    if remaining then
        pullGroupPartners(state, starterPlayer, alive)
        return
    end

    state.wonAt = elapsed
end

function content.onAbort(player, area)
    local state = content:runOf(area)
    if state == nil or state.done then return end

    if content:closeIfOwnerGone(player, area) then return end

    -- An abort during the hold keeps the won fight.
    local activeQuest = player:getQuest(questId)
    if state.wonAt and isEnteringRun(state, player, activeQuest) then
        winDuty(state, area, player, activeQuest)
    else
        content:finishRun(state, area, player, failEject)
    end
end

return content
