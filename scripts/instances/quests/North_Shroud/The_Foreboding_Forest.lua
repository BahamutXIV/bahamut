-----------------------------------
-- Content: SimpleContentArc30001
-- Quest: The Foreboding Forest phase 5, zone 152
-- Wiki: https://bahamut.miraheze.org/wiki/The_Foreboding_Forest
-- Defeat bandit scout and return to the public quest route.
-----------------------------------

local contentName = 'SimpleContentArc30001'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.class.archer.THE_FOREBODING_FOREST
-- Runtime content updates are one second apart (src/map/map_engine.cpp).
local tickSeconds = 1
-- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-walkthroughs.csv, client_quest_id 110161.
local dutyLimitSeconds = 30 * 60
-- Arc200's three-second engage delay.
local engageDelaySeconds = 3
-- Duty origin uses the journal marker X/Z and the quest's chosen height/facing.
local publicReturn = { x = -1602.120, y = 31.527, z = -1854.220, rot = 0.000 }
-- Return failures 12 yalms beyond the radius-6 admission circle.
local failEject = { x = -1602.120, y = 31.527, z = -1842.220, rot = 0.000 }

-- One enemy is the minimal roster; its placement, level and combat tuning are authored in the population.
local spawnRoster =
{
    bahamut.battleNpcSpawn.NORTH_SHROUD.BANDIT_SCOUT_1,
}

-- Arc200's bind/objective ordering, with the sourced enemy display name.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.BANDIT_SCOUT, #spawnRoster },
    { bahamut.gameMessage.TIME_REMAINING,         30 },
}

function content.onCreate(starterPlayer, area, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        questRun = starterPlayer:getQuest(questId),
        done = false,
        ticks = 0,
        targets = {},
        engaged = {},
    }
    content:begin(area, state)
    director:addMember(starterPlayer)
    director:addMember(director)
    for _, spawnId in ipairs(spawnRoster) do
        local mob = content:spawnActive(area, spawnId)
        if mob == nil then
            content:finishRun(state, area, starterPlayer, nil)
            return
        end

        state.targets[#state.targets + 1] = mob.actorId
        director:addMember(mob)
    end

    director:startContentGroup()
end

function content.onUpdate(starterPlayer, area)
    if area == nil then return end

    local state = content:runOf(area)
    -- An area without a run must not release a newer run's party or HP lock.
    if state and state.done then return end

    if content:closeIfOwnerGone(starterPlayer, area) then return end

    local activeQuest = starterPlayer:getQuest(questId)
    if state.questRun == nil or not state.questRun:isValid() or activeQuest == nil or
        starterPlayer:getCharVar('Quest[' .. questId .. ']Prog') ~= 40 then
        content:finishRun(state, area, starterPlayer, failEject)
        return
    end

    state.ticks = state.ticks + 1
    local elapsed = state.ticks * tickSeconds
    -- Follow Arc200's knockout release in place.
    if starterPlayer:isDead() then
        content:finishRun(state, area, starterPlayer, nil)
        return
    end

    if elapsed >= dutyLimitSeconds then
        content:finishRun(state, area, starterPlayer, failEject)
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)

    local alive = content:mobsById(area:getMobs())

    local remaining = false
    for _, actorId in ipairs(state.targets) do
        local mob = alive[actorId]
        if mob ~= nil then
            remaining = true
            if elapsed >= engageDelaySeconds and not state.engaged[actorId] then
                state.engaged[actorId] = true
                bahamut.ally.engageTarget(mob, starterPlayer)
            end
        else
            -- Confirm a real death, including a kill before the first update; removal alone never wins.
            local target = starterPlayer:getActorInInstance(actorId)
            if target == nil or target:getHP() ~= 0 then remaining = true end
        end
    end

    if remaining then return end

    -- A fresh hook handle persists the win before returning; an interrupted later scene can retry.
    local result = activeQuest:transition(
        {
            milestone = 'ambush:won',
            prog = { from = 40, to = 45 },
            journal = { phase = 6 },
            cause = 'immediate',
        })
    if result ~= 'applied' then return end

    activeQuest:updateENpcs()
    attentionMessage(starterPlayer, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, questId)
    sendSignal(bahamut.instance.outcomes.SimpleContentArc30001.winSignal)
    content:finishRun(state, area, starterPlayer, publicReturn)
end

function content.onAbort(player, area)
    local state = content:runOf(area)
    if state == nil or state.done then return end

    if not content:closeIfOwnerGone(player, area) then
        content:finishRun(state, area, player, failEject)
    end
end

return content
