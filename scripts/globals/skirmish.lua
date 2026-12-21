-----------------------------------
-- Skirmish
-- Storm Captain Loetahlsyn's isles: the party gate, the entry into a private
-- copy of the isle, the encounter, the outcome and the exit. The catalog is
-- scripts/data/skirmishes.lua. Each isle's content file builds its run here.
-----------------------------------

require('globals/interaction/content')

bahamut = bahamut or {}
bahamut.skirmish = bahamut.skirmish or {}

local skirmish = bahamut.skirmish

Skirmish = Skirmish or Content:extend({ scope = 'privateArea' })

for _, isle in pairs(skirmish.isles or {}) do
    Content.declare(isle.areaName, { script = isle.script })
end

-- The director's synchronized state: 1 starts the duty timer, 3 cancels it.
local directStart = 1
local directEnd = 3
-- A newcomer's client may spawn the director after its first tick in the
-- area, so the timer state goes out on this many ticks after each arrival.
local syncTicks = 3

local function isleByChoice(choice)
    for key, isle in pairs(skirmish.isles) do
        if isle.choice == choice then
            return key, isle
        end
    end

    return nil
end

local function isleByExitGuide(classId)
    for key, isle in pairs(skirmish.isles) do
        if isle.exitGuide.classId == classId then
            return key, isle
        end
    end

    return nil
end

-- The party gate: leadership, size, then each member. Returns the helpers'
-- actor ids, or nil, the reason and the member it names.
function skirmish.gate(player, now)
    local rules = skirmish.rules
    if player:getPartyRoster() ~= nil and not player:isPartyLeader() then
        return nil, 'notLeader', player
    end

    local entrants, refusal = player:getPartyEntrants(rules.maxParty)
    if entrants == nil then
        return nil, refusal == 'partyTooLarge' and 'partySize' or 'notReady', player
    end

    if #entrants + 1 < rules.minParty then
        return nil, 'partySize', player
    end

    local everyone = { player }
    for _, entrant in ipairs(entrants) do everyone[#everyone + 1] = entrant end

    for _, member in ipairs(everyone) do
        if member:getLevel() < rules.minLevel or not (member:isDiscipleOfWar() or member:isDiscipleOfMagic()) then
            return nil, 'level', member
        end

        if (member.gcCurrent or 0) == 0 then
            return nil, 'grandCompany', member
        end

        if (member.skirmishTimer or 0) > now then
            return nil, 'lockout', member
        end
    end

    local ids = {}
    for _, entrant in ipairs(entrants) do ids[#ids + 1] = entrant.actorId end

    return ids
end

-- Creates the isle's private copy for the leader and party and lands the
-- leader at the isle's entry. The party follows natively.
function skirmish.enter(key, player, ids)
    local isle = skirmish.isles[key]
    local area = player:getZone():createPartyContentArea(player, ids, skirmish.rules.maxParty,
        skirmish.areaPath, isle.script, isle.areaName, isle.director, isle.zoneId)
    if area == nil then
        return false
    end

    local director = area:getContentDirector()
    player:addDirector(director)
    director:startDirector(false)
    player:setLoginDirector(director)

    local entry = isle.entry
    getWorldManager():changeZoneContent(player, area, entry.x, entry.y, entry.z, entry.rot, entry.spawnType)
    return true
end

function skirmish.warpOut(player)
    local exit = skirmish.exit
    getWorldManager():changeZone(player, nil, 0, exit.spawnType, exit.x, exit.y, exit.z, exit.rot, exit.zoneId)
end

-- The exit guide's talk: choice 1 is Yes and takes this player back to Limsa
-- Lominsa. The leader's exit closes the isle, which returns everyone still on it.
local function useExitGuide(player)
    local choice = callClientFunction(player, 'processReturnAsk', player)
    player:endEvent()
    if choice ~= 1 then
        return
    end

    if player:ownsContentArea() then
        player:getZone():contentFinished()
    end

    skirmish.warpOut(player)
end

-- Storm Captain Loetahlsyn: processWarpAsk names the isle, then the gate. A
-- refusal plays the client's requirement lines. The retry timer has none.
function skirmish.talk(player, npc)
    if isleByExitGuide(npc.actorClassId) ~= nil then
        useExitGuide(player)
        return
    end

    local key = isleByChoice(callClientFunction(player, 'processWarpAsk', player))
    if key == nil then
        player:endEvent()
        return
    end

    local ids, reason, member = skirmish.gate(player, player:getServerTime())
    if ids == nil then
        if reason == 'lockout' then
            player:sendMessage(bahamut.messageType.SYSTEM, '',
                string.format('%s is still waiting for the Skirmish retry timer.', member:getName()))
        else
            callClientFunction(player, 'processNotWarp', player)
        end

        player:endEvent()
        return
    end

    player:endEvent()
    skirmish.enter(key, player, ids)
end

-- Encounter

-- Whether every listed enemy has fallen. A defeated enemy leaves area:getMobs()
-- but still answers with 0 HP. One not yet published counts as standing.
local function defeated(run, player, alive, actorIds)
    for _, actorId in ipairs(actorIds) do
        if not run.defeated[actorId] then
            if alive[actorId] then
                return false
            end

            local target = player:getActorInInstance(actorId)
            if target == nil or target:getHP() ~= 0 then
                return false
            end

            run.defeated[actorId] = true
        end
    end

    return true
end

-- Spawns the rows and returns their actor ids, or nil when any spawn is refused.
local function spawnGroup(content, run, area, spawnIds)
    local director = area:getContentDirector()
    local actorIds = {}
    for _, spawnId in ipairs(spawnIds) do
        local mob = content:spawnActive(area, spawnId)
        if mob == nil then
            return nil
        end

        director:addMember(mob)
        content:track(run, mob.actorId)
        actorIds[#actorIds + 1] = mob.actorId
    end

    return actorIds
end

local function shuffledPoints(count)
    local points = {}
    for point = 0, count - 1 do points[#points + 1] = point end

    for i = #points, 2, -1 do
        local j = math.random(i)
        points[i], points[j] = points[j], points[i]
    end

    return points
end

-- Every enemy of the isle's opening: Locke's Lie's four fronts together,
-- Turtleback Island's first attacker on the first dealt point.
local function spawnOpening(content, run, area)
    local isle = run.isle
    if isle.fronts ~= nil then
        for _, front in ipairs(isle.fronts) do
            local ids = spawnGroup(content, run, area, front)
            if ids == nil then return false end

            run.fronts[#run.fronts + 1] = ids
        end

        return true
    end

    run.points = shuffledPoints(isle.pointCount)
    local ids = spawnGroup(content, run, area, { isle.waves[1] + run.points[1] })
    if ids == nil then return false end

    run.fronts[1] = ids
    run.nextWaveAt = isle.waveSeconds
    return true
end

-- The next Turtleback attacker joins when the current one falls or its time runs out.
local function advanceWaves(content, run, area, alive, elapsed)
    local isle = run.isle
    local wave = #run.fronts
    if wave >= #isle.waves then
        return true
    end

    if not defeated(run, run.owner, alive, run.fronts[wave]) and elapsed < run.nextWaveAt then
        return true
    end

    local ids = spawnGroup(content, run, area, { isle.waves[wave + 1] + run.points[wave + 1] })
    if ids == nil then return false end

    run.fronts[wave + 1] = ids
    run.nextWaveAt = elapsed + isle.waveSeconds
    return true
end

local function frontsDown(run, alive)
    local isle = run.isle
    if isle.fronts == nil and #run.fronts < #isle.waves then
        return false
    end

    for _, ids in ipairs(run.fronts) do
        if not defeated(run, run.owner, alive, ids) then
            return false
        end
    end

    return true
end

local function spawnFinal(content, run, area)
    local isle = run.isle
    local spawnIds = isle.fronts ~= nil and isle.final or { isle.final + run.points[#isle.waves + 1] }
    run.final = spawnGroup(content, run, area, spawnIds)
    return run.final ~= nil
end

-- The outcome: the lockout for every entrant, the timer's end and, on a win,
-- one Giantsgall weapon for one entrant still standing.
local function settle(run, area, won)
    run.settled = true
    local rules = skirmish.rules
    local recipientId, itemId = 0, 0
    if won then
        local standing = run.content:livePlayers(area)
        if #standing > 0 then
            recipientId = standing[math.random(#standing)].actorId
            itemId = skirmish.rewardItems[math.random(#skirmish.rewardItems)]
        end
    end

    run.owner:settleSkirmish(won and rules.winLockoutSeconds or rules.lossLockoutSeconds, recipientId, itemId)
    run.owner:syncSkirmishDirector(won and 0 or run.limitAt, directEnd)
end

-- Ends the run: the isle closes, which returns the party, and the leader goes
-- back to Limsa Lominsa.
local function finish(run, area)
    run.done = true
    run.content:sendLine(area, bahamut.gameMessage.UNBOUND_FROM_DUTY)
    run.content:clearRun(run)
    area:contentFinished()
    skirmish.warpOut(run.owner)
end

local function win(run, area)
    settle(run, area, true)
    run.phase = 'won'
    local guide = run.isle.exitGuide
    area:spawnActor(guide.classId, 'Skirmish_Exit_Guide', guide.x, guide.y, guide.z, guide.rot)
end

local function lose(run, area, elapsed, delay)
    settle(run, area, false)
    run.phase = 'lost'
    run.returnAt = elapsed + delay
end

-- New arrivals get the director's timer state. A resend is harmless, since
-- the client starts the timer once. Native answers false while an entrant is
-- still loading, and those ticks do not count.
local function syncArrivals(run, players)
    for _, player in ipairs(players) do
        if not run.seen[player.actorId] then
            run.seen[player.actorId] = true
            run.syncLeft = syncTicks
        end
    end

    if run.syncLeft > 0 and run.owner:syncSkirmishDirector(run.limitAt, directStart) == true then
        run.syncLeft = run.syncLeft - 1
    end
end

local function onCreate(content, key, player, area, director)
    local run = content:begin(area,
        {
            content = content,
            key = key,
            isle = skirmish.isles[key],
            ownerId = player:getID(),
            owner = player,
            limitAt = player:getServerTime() + skirmish.rules.limitSeconds,
            phase = 'battle',
            fronts = {},
            defeated = {},
            seen = {},
            syncLeft = 0,
        })

    director:addMember(player)
    director:addMember(director)
    if not spawnOpening(content, run, area) then
        content:clearRun(run)
        area:contentFinished()
        return
    end

    director:startContentGroup()
end

local function onUpdate(content, player, area)
    if area == nil then return end

    local run = content:runOf(area)
    if run == nil or run.done then return end

    run.owner = player
    -- A leader who leaves before the outcome loses the run. The settle must
    -- precede the close, which ends the area native settles against. A leader
    -- in another private area keeps the run until the isle can close.
    if not content:ownerPresent(player, area) then
        if not run.settled then
            settle(run, area, false)
        end

        content:closeIfOwnerGone(player, area)
        return
    end

    local rules = skirmish.rules
    local elapsed = area.runElapsedSeconds
    local players = content:listOf(area:getPlayers())
    syncArrivals(run, players)

    if run.phase == 'lost' then
        if elapsed >= run.returnAt then finish(run, area) end

        return
    end

    -- A won isle stays open for the exit guide until the original limit.
    if elapsed >= rules.limitSeconds then
        if run.phase == 'battle' then settle(run, area, false) end

        finish(run, area)
        return
    end

    if run.phase == 'won' then return end

    content:sendReminders(run, area, elapsed)

    -- area:getPlayers() skips a knocked-out player, so an empty roster after
    -- the first arrival is a wipe.
    if next(run.seen) ~= nil and #content:livePlayers(area) == 0 then
        run.downSince = run.downSince or elapsed
        if elapsed - run.downSince >= rules.wipeGraceSeconds then
            lose(run, area, elapsed, rules.defeatReturnSeconds)
        end

        return
    end

    run.downSince = nil
    local alive = {}
    for _, mob in ipairs(content:listOf(area:getMobs())) do
        if mob then alive[mob.actorId] = true end
    end

    if run.final == nil then
        if run.isle.fronts == nil and not advanceWaves(content, run, area, alive, elapsed) then
            lose(run, area, elapsed, 0)
            return
        end

        if frontsDown(run, alive) and not spawnFinal(content, run, area) then
            lose(run, area, elapsed, 0)
        end

        return
    end

    if defeated(run, player, alive, run.final) then
        win(run, area)
    end
end

local function onAbort(content, player, area)
    local run = content:runOf(area)
    if run ~= nil and not run.done then
        run.owner = player
        if not run.settled then
            settle(run, area, false)
        end

        content:clearRun(run)
    end

    area:contentFinished()
end

-- The content object of one isle. Native calls its hooks without a receiver.
function skirmish.newContent(key)
    local content = Skirmish:new({ name = skirmish.isles[key].areaName })

    function content.onCreate(player, area, director)
        onCreate(content, key, player, area, director)
    end

    function content.onUpdate(player, area)
        onUpdate(content, player, area)
    end

    function content.onAbort(player, area)
        onAbort(content, player, area)
    end

    -- A teardown with no outcome, such as the leader's logout, settles the
    -- loss while native still holds the area and its roster. A failed
    -- creation's rollback also lands here. Native marks the area admitted
    -- only once the create committed, so a rollback charges nothing.
    function content.onDestroy(player, area, director)
        local run = content:runOf(area)
        if run ~= nil and area.admitted and not run.done and not run.settled then
            run.owner = player
            settle(run, area, false)
        end

        Content.onDestroy(content, player, area, director)
    end

    return content
end

return skirmish
