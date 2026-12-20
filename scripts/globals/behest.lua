-----------------------------------
-- Behest content
-- The class behind each battlewarden Behest run. Native owns the schedule,
-- sign-up, timers and payout gate. A Behest script owns spawns, waves and rewards.
-----------------------------------

require('globals/interaction/content')

-- The host stands in the public zone while the run lasts.
Behest = Behest or Content:extend({})

Content.declare('Behest',
    {
        script = 'behests/standard',
    })

local function rules()
    return bahamut.behests.rules
end

-- Rounds a non-negative value * percent / 100 half away from zero.
local function percentOf(value, percent)
    return math.floor((value * percent + 50) / 100)
end

-- Participants past the first, counted up to a full party.
local function extraParticipants(count)
    return math.max(1, math.min(rules().fullParty, count)) - 1
end

-- Complete pairs beyond a full party.
function Behest.pairs(count)
    return math.floor(math.max(0, count - rules().fullParty) / 2)
end

function Behest.enemyLevel(recommended, average, count, final)
    local r = rules()
    local level = math.max(recommended, average)
    if count >= r.fullParty then
        level = level + r.fullPartyLevels
    elseif count >= r.lightParty then
        level = level + r.lightPartyLevels
    end

    -- The final group stays one level above the others even at the cap.
    level = math.min(recommended + r.levelSpan + Behest.pairs(count), level + Behest.pairs(count))
    return level + (final and 1 or 0)
end

function Behest.enemyCount(base, count)
    return math.ceil(base * (100 + rules().countPercent * extraParticipants(count)) / 100)
end

function Behest.hpScale(count)
    local r = rules()
    return (100 + r.hpPercent * extraParticipants(count) + r.hpPairPercent * Behest.pairs(count)) / 100
end

-- Percent of the full payout a roster below a full party keeps.
local function rosterPercent(count)
    return 100 - rules().missingPercent * (rules().fullParty - math.max(1, math.min(rules().fullParty, count)))
end

-- Gil for one claim: the uncleared bonus, then the frozen roster size.
function Behest.gil(site, visit)
    local base = site.gil or rules().gil[visit.siteLevel] or 0
    local boosted = percentOf(base, 100 + rules().unclearedPercent * visit.uncleared)
    return percentOf(boosted, rosterPercent(visit.startParticipants))
end

-- EXP for one claim: the time tier, the player's level, the uncleared bonus, then the roster.
function Behest.exp(visit)
    local r = rules()
    local tier = r.exp[visit.siteLevel]
    if tier == nil then
        return 0
    end

    local reward = visit.clearSeconds <= r.earlySeconds and tier[2] or tier[1]
    local recommended = visit.siteLevel
    local observed = r.underLevel[recommended]
    if visit.level >= recommended + r.highLevelOffset then
        reward = percentOf(reward, 50)
    elseif visit.level >= recommended then
        reward = reward
    elseif observed and observed[visit.level] then
        reward = math.floor((reward * observed[visit.level] * 2 + observed.full) / (2 * observed.full))
    else
        reward = percentOf(reward, math.max(50, 100 - 5 * (recommended - visit.level)))
    end

    reward = percentOf(reward, 100 + r.unclearedPercent * visit.uncleared)
    local count = visit.startParticipants
    local percent = count <= r.fullParty and rosterPercent(count) or 100 + r.expPairPercent * Behest.pairs(count)
    return percentOf(reward, percent)
end

-- The completion warp point stands in for the camp's battlewarden: a member claims there,
-- sees the guildleve reward dialog, then may return to the camp.
function Behest.warpPointTalk(player, npc)
    local visit = player:visitBehest(npc.actorId)
    if not visit or not visit.valid or not visit.registered then
        player:endEvent()
        return
    end

    if visit.reward then
        local gil = Behest.gil(bahamut.behests.sites[visit.wardenClassId] or {}, visit)
        if not player:claimBehestReward(npc.actorId, visit.cycle, gil, Behest.exp(visit)) then
            player:sendMessage(bahamut.messageType.SYSTEM, '', 'The reward is no longer available.')
            player:endEvent()
            return
        end

        bahamut.guildleve.showRegionalReward(player,
            {
                guildleveId = bahamut.behests.rewardGuildleves[visit.wardenClassId] or 0,
                elapsedSeconds = visit.clearSeconds,
                completionGil = gil,
            })
    end

    -- As at a guildleve's point, choice 3 returns. The camp is the only destination.
    if callClientFunction(player, 'eventTalkGuildleveWarp', visit.returnAetheryteId, 0) == 3 then
        local outcome = player:endBehest(npc.actorId, visit.cycle, 1, 0, 0)
        if outcome and outcome.returnFailed then
            player:sendMessage(bahamut.messageType.SYSTEM, '', 'The return to camp failed.')
        end
    end

    player:endEvent()
end

local function shuffle(list)
    for index = #list, 2, -1 do
        local swap = math.random(index)
        list[index], list[swap] = list[swap], list[index]
    end

    return list
end

local function distance(a, x, y, z)
    local dx, dy, dz = a[1] - x, a[2] - y, a[3] - z
    return dx * dx + dy * dy + dz * dz
end

-- Visits entries nearest-first, each step from the last entry chosen.
local function route(entries, x, y, z, position)
    local remaining = {}
    for index = 1, #entries do
        remaining[index] = entries[index]
    end

    local ordered = {}
    while #remaining > 0 do
        local nearest, best = 1, math.huge
        for index = 1, #remaining do
            local candidate = distance(position(remaining[index]), x, y, z)
            if candidate < best then
                nearest, best = index, candidate
            end
        end

        local chosen = table.remove(remaining, nearest)
        ordered[#ordered + 1] = chosen
        local at = position(chosen)
        x, y, z = at[1], at[2], at[3]
    end

    return ordered, x, y, z
end

local function circlePosition(circle)
    return { circle.x, circle.y, circle.z }
end

local function pointPosition(point)
    return point
end

-- Splits the circles into stages of exact points along one route from the camp.
local function stages(site, objectiveCount, mobCount)
    local circles = route(site.circles, site.origin.x, site.origin.y, site.origin.z, circlePosition)
    local points = 0
    local perCircle = {}
    for index = 1, #circles do
        points = points + #circles[index].points
        perCircle[index] = 1
    end

    local desired = math.min(points, math.max(1, objectiveCount, math.ceil(mobCount / rules().mobsPerStage)))
    local count = #circles
    while count < desired do
        local split, best = nil, 0
        for index = 1, #circles do
            local share = #circles[index].points / perCircle[index]
            if perCircle[index] < #circles[index].points and share > best then
                split, best = index, share
            end
        end

        if split == nil then
            break
        end

        perCircle[split] = perCircle[split] + 1
        count = count + 1
    end

    local result = {}
    local x, y, z = site.origin.x, site.origin.y, site.origin.z
    for index = 1, #circles do
        local ordered = route(circles[index].points, x, y, z, pointPosition)
        local taken = 0
        for stage = 1, perCircle[index] do
            local size = math.ceil((#ordered - taken) / (perCircle[index] - stage + 1))
            local stagePoints = {}
            for offset = 1, size do
                stagePoints[offset] = ordered[taken + offset]
            end

            taken = taken + size
            -- The marker is the stage point nearest the stage's centre.
            local cx, cy, cz = 0, 0, 0
            for _, point in ipairs(stagePoints) do
                cx, cy, cz = cx + point[1], cy + point[2], cz + point[3]
            end

            cx, cy, cz = cx / size, cy / size, cz / size
            local marker = route(stagePoints, cx, cy, cz, pointPosition)[1]
            result[#result + 1] = { points = stagePoints, marker = marker }
            local last = stagePoints[size]
            x, y, z = last[1], last[2], last[3]
        end
    end

    return result
end

-- Rolls one run: the objectives, then waves of exact points stage by stage.
-- info carries the roster size, mean level and suggested level frozen at the start.
function Behest.roll(site, info)
    local count = math.max(1, info.participants)
    local pool = site.pools[math.random(#site.pools)]
    local available = shuffle({ unpack(pool.objectives) })
    local most = math.min(pool.max, #available, 4)
    local picked = math.random(math.min(pool.min, most), most)
    local objectives = {}
    local queue = {}
    for index = 1, picked do
        local entry = available[index]
        local budget = math.random(math.min(entry.min, entry.max), math.max(entry.min, entry.max))
        local total = Behest.enemyCount(math.max(1, math.ceil(budget / entry.cost)), count)
        objectives[index] = { classId = entry.classId, count = total, minLevel = entry.minLevel, maxLevel = entry.maxLevel }
        for _ = 1, total do
            queue[#queue + 1] = index
        end
    end

    shuffle(queue)
    local waves = {}
    local stageList = stages(site, picked, #queue)
    local cursor = 1
    for index, stage in ipairs(stageList) do
        local remaining = math.ceil((#queue - cursor + 1) / (#stageList - index + 1))
        while remaining > 0 and cursor <= #queue do
            shuffle(stage.points)
            local wave = { mobs = {}, marker = { x = stage.marker[1], y = stage.marker[2], z = stage.marker[3] } }
            for offset = 1, math.min(#stage.points, remaining) do
                if cursor > #queue then
                    break
                end

                local point = stage.points[offset]
                wave.mobs[#wave.mobs + 1] = { objective = queue[cursor], x = point[1], y = point[2], z = point[3] }
                cursor = cursor + 1
            end

            remaining = remaining - #wave.mobs
            waves[#waves + 1] = wave
        end
    end

    for index, wave in ipairs(waves) do
        local final = index == #waves
        local level = Behest.enemyLevel(info.recommendedLevel, info.averageLevel, count, final)
        for _, mob in ipairs(wave.mobs) do
            local objective = objectives[mob.objective]
            -- A fixed-level objective scales from its own level the same way.
            mob.level = objective.minLevel and
                Behest.enemyLevel(math.random(objective.minLevel, objective.maxLevel), info.averageLevel, count, final) or
                level
        end

        wave.hpScale = Behest.hpScale(count)
    end

    waves[1].objectives = objectives
    return waves
end
