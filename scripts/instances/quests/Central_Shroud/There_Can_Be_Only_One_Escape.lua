-----------------------------------
-- Content: SimpleContentArc30601
-- Quest: There Can Be Only One phase 1, zone 150
-- Wiki: https://bahamut.miraheze.org/wiki/There_Can_Be_Only_One
-- Reach safety without requiring the yarzon invader's death.
-----------------------------------

local contentName = 'SimpleContentArc30601'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.class.archer.THERE_CAN_BE_ONLY_ONE
-- Runtime content updates are one second apart (src/map/map_engine.cpp).
local tickSeconds = 1
-- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-walkthroughs.csv, client_quest_id 110162.
local dutyLimitSeconds = 30 * 60
-- Arc200's three-second engage delay.
local engageDelaySeconds = 3
-- Marker 11016206 X/Z anchors the origin; height 5 and facing 0 are authored.
local publicReturn = { x = -383.130, y = 5.000, z = -542.290, rot = 0.000 }
-- Safety is 20 yalms north of the origin, radius 6; retail establishes movement, not an endpoint.
local escapeEndpoint = { x = -383.130, z = -522.290 }
local escapeRadius = 6
-- Failure returns 12 yalms outside the radius-6 search trigger at marker 11016201.
local failEject = { x = -412.367, y = 5.000, z = -433.510, rot = 0.000 }

-- One invader is the minimal roster; placement, level and tuning are authored in the population.
local spawnRoster =
{
    bahamut.battleNpcSpawn.CENTRAL_SHROUD.YARZON_INVADER_1,
}

-- Entry message order follows Arc200, with no defeat objective for an escape.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.TIME_REMAINING, 30 },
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

        state.targets[mob.actorId] = true
        director:addMember(mob)
    end

    director:startContentGroup()
end

function content.onUpdate(starterPlayer, area)
    if area == nil then return end

    local state = content:runOf(area)
    if state and state.done then return end

    if content:closeIfOwnerGone(starterPlayer, area) then return end

    local activeQuest = starterPlayer:getQuest(questId)
    if state.questRun == nil or not state.questRun:isValid() or activeQuest == nil or
        starterPlayer:getCharVar('Quest[' .. questId .. ']Prog') ~= 10 then
        content:finishRun(state, area, starterPlayer, failEject)
        return
    end

    state.ticks = state.ticks + 1
    local elapsed = state.ticks * tickSeconds
    -- Arc200's knockout release in place.
    if starterPlayer:isDead() then
        content:finishRun(state, area, starterPlayer, nil)
        return
    end

    if elapsed >= dutyLimitSeconds then
        content:finishRun(state, area, starterPlayer, failEject)
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)

    if elapsed >= engageDelaySeconds then
        for _, mob in ipairs(area:getMobs()) do
            if state.targets[mob.actorId] and not state.engaged[mob.actorId] then
                state.engaged[mob.actorId] = true
                bahamut.ally.engageTarget(mob, starterPlayer)
            end
        end
    end

    local position = starterPlayer:getPos()
    if (position[0] - escapeEndpoint.x) ^ 2 + (position[2] - escapeEndpoint.z) ^ 2 > escapeRadius ^ 2 then return end

    local result = activeQuest:transition(
        {
            milestone = 'escape:won',
            prog = { from = 10, to = 20 },
            journal = { phase = 2 },
            cause = 'immediate',
        })
    if result ~= 'applied' then return end

    activeQuest:updateENpcs()
    attentionMessage(starterPlayer, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, questId)
    sendSignal(bahamut.instance.outcomes.SimpleContentArc30601.winSignal)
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
