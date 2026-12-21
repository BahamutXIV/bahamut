-----------------------------------
-- Content: SimpleContentCom0g501
-- Quest: Their Finest Hour phase 2, zone 154
-- Wiki: https://bahamut.miraheze.org/wiki/Their_Finest_Hour
-- Defeat the clay golem and its three tenders at the Rootslake (FuGXsBkM3IM, 9QbPDADctoI, b0cOBp8V3PI).
-----------------------------------

local contentName = 'SimpleContentCom0g501'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR

-- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
local tickSeconds = 1.0
-- 'There are 30 minutes remaining.' (FuGXsBkM3IM 4:48, sCHYiUi-444 5:13).
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
-- The timer line trails the objective within a few seconds (FuGXsBkM3IM 4:46-4:48, 9QbPDADctoI 9:06-9:11).
-- The delay within that window.
local timerLineSeconds = 5
-- 'Objectives complete' follows the last kill by 3-9 s (b0cOBp8V3PI 08:31-08:36, 9QbPDADctoI 10:29).
-- The delay within that range.
local winDelaySeconds = 5
-- Now Loading follows the objectives line by about 3 s (FuGXsBkM3IM 6:17-6:20).
-- The delay.
local exitDelaySeconds = 3
-- Calibration, not retail: the duty boundary.
local boundaryRadius = 45

-- Retail returns the winner near the entry and asks into the Rootslake instance a few steps
-- on (FuGXsBkM3IM 6:20-6:29, 9QbPDADctoI 10:27-10:47). One spot for every exit, past the
-- entry's radius-6 push circle facing the post, so neither a win nor a failure lands inside
-- an armed push. y is the zone navmesh ground height.
local exitSpot = { x = 1596.500, y = 0.069, z = 1266.800, rot = 0.787 }

-- Population bindings: bahamut:data/zones/south_shroud/mobs.yaml.
-- The golem alone does not complete the duty. The whole group must fall (FuGXsBkM3IM 6:01-6:17).
local spawnIds =
{
    bahamut.battleNpcSpawn.SOUTH_SHROUD.CLAY_GOLEM_1,
    bahamut.battleNpcSpawn.SOUTH_SHROUD.GOLEM_TENDER_1,
    bahamut.battleNpcSpawn.SOUTH_SHROUD.GOLEM_TENDER_2,
    bahamut.battleNpcSpawn.SOUTH_SHROUD.GOLEM_TENDER_3,
}

-- The log order is bound -> quest items -> objective -> timer
-- (FuGXsBkM3IM 4:46-4:48, 9QbPDADctoI 9:06-9:11).
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_QUEST_ITEMS_DUTY_CAN_USED },
    -- Gap: retail prints 'Use Earthbreaker to defeat the clay golem's group.', a worldMaster row not yet
    -- identified. Row 51003 with the clay golem's name and the group count stands in for it.
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP,       bahamut.displayName.CLAY_GOLEM, #spawnIds },
    { bahamut.gameMessage.TIME_REMAINING,               dutyLimitMinutes,               at = timerLineSeconds },
}

-- Objectives complete, Earthbreaker disposed of and journal, then the load out after
-- exitDelaySeconds (FuGXsBkM3IM 6:17-6:22, 9QbPDADctoI 10:29).
-- Gap: only the starter is credited, loses Earthbreaker and is returned. A party member
-- keeps Prog 30 and Earthbreaker, as in the sibling duties.
local function winDuty(state, area, player, activeQuest, elapsed)
    attentionMessage(player, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, questId)
    -- Gap: the 'You dispose of Earthbreaker.' row is unidentified, so the removal is silent.
    -- A refused advance keeps Prog 30, and the entry re-grants Earthbreaker.
    if bahamut.questItems.has(player, bahamut.item.EARTHBREAKER) then
        player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(bahamut.item.EARTHBREAKER, 1)
    end

    local result = activeQuest:transition(
        {
            milestone = 'battle:won',
            prog = { from = 30, to = 40 },
            journal = { phase = 3 },
            cause = 'immediate',
        })
    if result == 'applied' then
        activeQuest:updateENpcs()
    end

    state.exitElapsed = elapsed
end

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        questRun = starterPlayer:getQuest(questId),
        done = false,
        ticks = 0,
    }
    content:begin(contentArea, state)
    director:addMember(starterPlayer)
    director:addMember(director)
    state.seen = {}
    if not content:spawnTargets(state, contentArea, director, spawnIds) then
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
    -- The win already wrote Prog, so the exit runs ahead of the Prog check.
    if state.exitElapsed then
        if elapsed - state.exitElapsed >= exitDelaySeconds then
            -- Gap: retail logs the unbind after the load out (FuGXsBkM3IM 6:23, 9QbPDADctoI 10:27).
            -- The line rides before the warp here, as in the sibling duties.
            content:finishRun(state, area, starterPlayer, exitSpot)
        end

        return
    end

    -- Writes need this hook's fresh handle; a cached handle silently loses them.
    -- The retained questRun handle checks only the entering run's identity.
    local activeQuest = starterPlayer:getQuest(questId)
    if state.questRun == nil or not state.questRun:isValid() or activeQuest == nil or
        starterPlayer:getCharVar('Quest[' .. questId .. ']Prog') ~= 30 then
        content:finishRun(state, area, starterPlayer, exitSpot)
        return
    end

    -- Calibration, not retail: a knockout releases the duty in place.
    if starterPlayer:isDead() then
        content:finishRun(state, area, starterPlayer, nil)
        return
    end

    local pos = starterPlayer:getPos()
    if elapsed >= dutyLimitSeconds or
        (pos[0] - bahamut.companyFieldPosts.theirFinestHour.x) ^ 2 + (pos[2] - bahamut.companyFieldPosts.theirFinestHour.z) ^ 2 > boundaryRadius ^ 2 then
        content:finishRun(state, area, starterPlayer, exitSpot)
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)
    content:sendReminders(state, area, elapsed)

    if state.wonElapsed then
        if elapsed - state.wonElapsed >= winDelaySeconds then
            winDuty(state, area, starterPlayer, activeQuest, elapsed)
        end

        return
    end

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

    if not remaining then
        state.wonElapsed = elapsed
    end
end

function content.onAbort(player, area)
    local state = content:runOf(area)
    if state == nil or state.done then return end

    if not content:closeIfOwnerGone(player, area) then
        content:finishRun(state, area, player, exitSpot)
    end
end

return content
