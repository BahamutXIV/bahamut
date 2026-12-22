-----------------------------------
-- Content: SimpleContentCom0u601
-- Quest: Know Your Enemy phase 1, zone 172
-- Wiki: https://bahamut.miraheze.org/wiki/Know_Your_Enemy
-- Defeat Charledore the Steadfast alone in the field (DO6X-AQDdZc).
-----------------------------------

local contentName = 'SimpleContentCom0u601'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.grandCompany.immortalFlames.KNOW_YOUR_ENEMY

-- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
local tickSeconds = 1.0
-- The opener announces 30 minutes remaining (DO6X-AQDdZc 0:00-0:06).
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
-- The time line follows the opener within a few seconds (DO6X-AQDdZc 0:00-0:06); the delay is
-- the sibling duty's.
local timeLineDelaySeconds = 3
-- Calibration, not retail: the sibling duties' leash radius.
local boundaryRadius = 45

-- Past the entry's radius-6 push circle on the post's floor height, facing it.
local failEject = { x = -1608.000, y = 55.710, z = 251.000, rot = 1.571 }

-- Population bindings: bahamut:data/zones/western_thanalan/mobs.yaml.
local spawnIds = { bahamut.battleNpcSpawn.WESTERN_THANALAN.CHARLEDORE_THE_STEADFAST }

-- Retail logs the objective before the bind (DO6X-AQDdZc 0:00); the native content transfer
-- already led with the 34108 instance line. worldMaster row 51003 renders the named
-- singular form when its count is 1 (xivl-client-data:manifests/tables.json worldMaster.csv row 51003).
local entryLines =
{
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.CHARLEDORE_THE_STEADFAST, #spawnIds },
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.TIME_REMAINING,         dutyLimitMinutes,                             at = timeLineDelaySeconds },
}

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
    -- Writes need this hook's fresh handle; a cached handle silently loses them.
    -- The retained questRun handle checks only the entering run's identity.
    local activeQuest = starterPlayer:getQuest(questId)
    if state.questRun == nil or not state.questRun:isValid() or activeQuest == nil or
        starterPlayer:getCharVar('Quest[' .. questId .. ']Prog') ~= 20 then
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
        (pos[0] - bahamut.companyFieldPosts.knowYourEnemy.x) ^ 2 + (pos[2] - bahamut.companyFieldPosts.knowYourEnemy.z) ^ 2 > boundaryRadius ^ 2 then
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
                -- Charledore waits at the post, so he engages the owner at once.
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

    attentionMessage(starterPlayer, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, questId)
    local result = activeQuest:transition(
        {
            milestone = 'battle:won',
            prog = { from = 20, to = 30 },
            journal = { phase = 2 },
            cause = 'immediate',
        })
    if result ~= 'applied' then
        content:finishRun(state, area, starterPlayer, failEject)
        return
    end

    -- The quest's notice plays the post-duel scene inside the instance, then ejects.
    starterPlayer:setCharVar('Quest[' .. questId .. ']ScenePending', 1)
    activeQuest:updateENpcs()
    content:finishRun(state, area, starterPlayer, nil)
    Quest.getByQuestId(questId):kickNoticeDirector(starterPlayer)
end

function content.onAbort(player, area)
    local state = content:runOf(area)
    if state == nil or state.done then return end

    if not content:closeIfOwnerGone(player, area) then
        content:finishRun(state, area, player, failEject)
    end
end

return content
