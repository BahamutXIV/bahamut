-----------------------------------
-- Instance Raid
-- The primal raids entered from a beastman aetheryte guide or a quest: the
-- entry gate, the raid director's notice event, the outcome signals the
-- encounter sends and the exit. The fight is the encounter content script.
-----------------------------------

require('globals/interaction/content')

bahamut = bahamut or {}
bahamut.instanceRaid = bahamut.instanceRaid or {}

local raid = bahamut.instanceRaid

Raid = Raid or Content:extend({ scope = 'privateArea' })

-- A wipe or the time limit goes to the raid event first, so it can show the
-- failure before the exit. The first call records the reason and the tick on
-- the run and signals; it returns false for any other reason, a missing owner
-- or a failure already raised, and the caller then exits at once.
function Raid:raiseFailure(run, outcome, owner, reason, tick)
    if owner == nil or (reason ~= 'ko' and reason ~= 'time') or run.failAt ~= nil then
        return false
    end

    run.failAt = tick
    run.failReason = reason
    outcome.signalFailure(owner, reason)
    return true
end

-- Texts the server sends; the client scripts carry none of them.
local text =
{
    PARTY_REQUIREMENTS = 52039,
    REQUIREMENTS = 52035,
    MEMBER_QUEST = 52048,
    LOOT_LIST = 52061,
    NOW_ENTERING = 52008,
}
raid.text = text

-- What the exit prints when the encounter ends the raid without the
-- director's failedEvent: 52054 for a wipe, 52010 for the time limit, 52065
-- otherwise, the texts failedEvent 2, 3 and 1 print.
local exitTexts =
{
    ko = 52054,
    time = 52010,
}
local exitTextDefault = 52065

local failedEventReasons =
{
    ko = 2,
    time = 3,
}

-- A raid without a coffer holds the party this long after the boss falls
-- before the exit [DESIGN].
local clearHoldSeconds = 8

-- The victory fanfare a leve's final kill plays, and the generic duty-complete line.
local fanfareTrack = 81
local objectivesCompleteText = 51027

-- A raid with a coffer leaves it and an exit beside the arena centre, and
-- warps whoever is still inside after clearExitSeconds.
local clearExitSeconds = 60
local cofferClass = 1200164
local exitClass = 1200250
local cofferOffset = { x = -8.0, z = 1.5 }
local exitOffset = { x = 8.0, z = 1.5 }
local clearObjectRotation = 1.56
-- The lid opens with a glow and stays open (slot 0101 of the casket models).
local cofferOpenAnimation = bahamut.animation.RAID_COFFER_OPEN
-- How long the timed exit waits on an owner still answering the exit's prompt.
local exitPromptGraceSeconds = 30

local raidPath = '/Area/PrivateArea/Occupancy/RaidDungeonSimple'

-- Signals are per raid and owner, so two parties in the same raid never
-- answer each other's notice event.
local function signalName(kind, key, ownerId)
    return string.format('instanceRaid:%s:%s:%d', kind, key, ownerId)
end

-- The encounter resends its clear until the area finishes. A resend that
-- lands while no signal waiter is parked is held for the next one, so each
-- notice event names its clear with a new serial and a stale one never ends
-- a later run.
raid.runSerials = raid.runSerials or {}

-- What party members wait on: the owner's wipe, its clear, and the clear's close.
local function memberSignalName(kind, key, ownerId)
    return signalName('member:' .. kind, key, ownerId)
end

-- Members parked on the close, so their own use of the exit ends their event.
raid.membersAwaitingClose = raid.membersAwaitingClose or {}

local function clearSignalName(key, ownerId)
    local serial = raid.runSerials[key .. ':' .. ownerId] or 0
    return signalName('clear', key, ownerId) .. ':' .. serial
end

-- Reason of the failure the notice event is about to show, by raid and owner.
raid.pendingFailures = raid.pendingFailures or {}

local function clearVar(key)
    return 'raid_cleared_' .. key
end

function raid.hasCleared(player, key)
    return (player:getCharVar(clearVar(key)) or 0) ~= 0
end

local function sendExitText(area, player, reason, def)
    local textId = exitTexts[reason] or exitTextDefault
    if area ~= nil then
        area:sendGameMessage(getWorldMaster(), textId, bahamut.messageType.SYSTEM, def.contentId)
    elseif player ~= nil then
        player:sendGameMessage(getWorldMaster(), textId, bahamut.messageType.SYSTEM, def.contentId)
    end
end

-- A raid definition's exit warp. A route with no raid.defs row passes its own
-- definition: contentId, exit = { x, y, z, rot, zoneId, spawnType } and the
-- fields runNotice reads.
function raid.warp(def, player)
    local exit = def.exit
    getWorldManager():changeZone(player, nil, 0, exit.spawnType, exit.x, exit.y, exit.z, exit.rot, exit.zoneId)
end

-- One exit for every end of the raid. Party members return natively when the
-- area finishes; the owner is warped to the raid's exit.
function raid.leave(def, area, reason, player, textShown)
    if reason ~= 'clear' and not textShown then
        sendExitText(area, player, reason, def)
    end

    if area ~= nil then
        area:contentFinished()
    elseif player ~= nil then
        player:getZone():contentFinished()
    end

    if player == nil then
        return
    end

    raid.warp(def, player)
end

function raid.exit(key, area, reason, player, textShown)
    raid.leave(raid.defs[key], area, reason, player, textShown)
end

-- The encounter's side of the raid. A content script receives one of these
-- and calls it to report the end of the fight; itKillsWithFire builds the same shape
-- for the Ifrit quest raid.
function raid.outcome(key)
    raid.pendingFailures[key] = raid.pendingFailures[key] or {}
    local pending = raid.pendingFailures[key]
    return
    {
        winSignal = function(owner)
            return clearSignalName(key, owner:getID())
        end,

        started = function(owner)
            raid.armLockout(key, owner)
        end,

        won = function(owner)
            raid.settleLockout(key, owner, true)
        end,

        signalFailure = function(owner, reason)
            raid.settleLockout(key, owner, false)
            pending[owner:getID()] = reason
            sendSignal(signalName('fail', key, owner:getID()))
        end,

        pendingFailure = function(owner)
            return pending[owner:getID()]
        end,

        clearFailure = function(owner)
            pending[owner:getID()] = nil
        end,

        exit = function(area, reason, owner)
            raid.exit(key, area, reason, owner)
        end,
    }
end

-- The clear and the reward key item. A raid with a coffer pays them to each
-- player who opens it; otherwise the owner's notice event pays them at the
-- clear, since the content area's roster holds no full player handles.
function raid.reward(key, player)
    local def = raid.defs[key]
    player:setCharVar(clearVar(key), 1)
    if def.rewardItem ~= nil then
        local keyItems = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS)
        if not keyItems:hasItem(def.rewardItem) then
            keyItems:addItem(def.rewardItem, 1, 1)
        end
    end
end

-- A run its owner abandons before an outcome locks as a loss does.
function raid.armLockout(key, owner)
    local def = raid.defs[key]
    if def.timerSlot ~= nil then
        owner:armRaidLockout(def.timerSlot, raid.lossLockoutSeconds)
    end
end

-- Locks the owner and every member ever admitted to the run, online or not.
function raid.settleLockout(key, owner, won)
    local def = raid.defs[key]
    if def.timerSlot ~= nil then
        owner:settleRaidLockout(def.timerSlot, won and raid.winLockoutSeconds or raid.lossLockoutSeconds)
    end
end

local function meetsClass(player, def)
    return player:getLevel() >= def.minLevel and
        (player:isDiscipleOfWar() or player:isDiscipleOfMagic())
end

local function meetsQuest(player, def)
    if def.requiresClear ~= nil then
        return raid.hasCleared(player, def.requiresClear)
    end

    if def.requiresQuest ~= nil then
        for _, questId in ipairs(def.requiresQuest) do
            if player:hasCompletedQuest(questId) then
                return true
            end
        end

        return false
    end

    return true
end

local function lockedOut(member, def, speaker)
    return def.timerSlot ~= nil and member:getContentTimer(def.timerSlot) > speaker:getServerTime()
end

-- The gate runs before the prompt so a refusal costs no answer. The native
-- party check covers range, class, life, zone, event and mount for every
-- member; level, class, the clear or quest and the retry timer are checked
-- here for everyone.
-- Up to partySize may enter: retail asked for a full party [DESIGN]. A quiet
-- check sends no refusal text.
function raid.getEntrants(player, key, quiet)
    local def = raid.defs[key]
    local entrants, refusal = player:getPartyEntrants(def.partySize)
    local function refuse(...)
        if not quiet then
            player:sendGameMessage(getWorldMaster(), ...)
        end
    end

    if entrants == nil then
        if refusal == 'partyTooLarge' then
            refuse(text.PARTY_REQUIREMENTS, bahamut.messageType.SYSTEM, def.contentId, def.minLevel, def.partySize)
        else
            refuse(text.REQUIREMENTS, bahamut.messageType.SYSTEM, def.contentId)
        end

        return nil
    end

    local everyone = { player }
    for _, entrant in ipairs(entrants) do everyone[#everyone + 1] = entrant end

    for _, member in ipairs(everyone) do
        if not meetsClass(member, def) then
            refuse(text.PARTY_REQUIREMENTS, bahamut.messageType.SYSTEM, def.contentId, def.minLevel, def.partySize)
            return nil
        end

        if not meetsQuest(member, def) then
            refuse(text.MEMBER_QUEST, bahamut.messageType.SYSTEM, member, def.contentId)
            refuse(text.REQUIREMENTS, bahamut.messageType.SYSTEM, def.contentId)
            return nil
        end

        if lockedOut(member, def, player) then
            if not quiet then
                player:sendMessage(bahamut.messageType.SYSTEM, '',
                    string.format('%s is still waiting for the raid retry timer.', member:getName()))
            end

            return nil
        end
    end

    local ids = {}
    for _, entrant in ipairs(entrants) do ids[#ids + 1] = entrant.actorId end

    return ids
end

-- The prompt parks the speaker while a helper's own events still run, so a
-- helper may have changed class since the gate. Rereads the helpers' level and
-- discipline; a party the native check no longer finds ready is left to the
-- native admission to refuse.
local function entrantsStillMeet(player, def, ids)
    local wanted = {}
    for _, id in ipairs(ids) do wanted[id] = true end

    local current = player:getPartyEntrants(def.partySize)
    if current == nil then
        return true
    end

    for _, entrant in ipairs(current) do
        if wanted[entrant.actorId] and not meetsClass(entrant, def) then
            return false
        end
    end

    return true
end

-- Puts the speaker in the raid area just created: its director, the entry
-- texts, the notice event and the zone change.
function raid.arrive(player, contentArea, contentId, entry)
    local director = contentArea:getContentDirector()
    player:addDirector(director)
    director:startDirector(false)
    player:setLoginDirector(director)

    player:sendGameMessage(getWorldMaster(), text.LOOT_LIST, bahamut.messageType.SYSTEM, contentId)
    player:sendGameMessage(getWorldMaster(), text.NOW_ENTERING, bahamut.messageType.SYSTEM, contentId)
    -- Retail kicks before the map change; the client starts it once the director has spawned.
    player:kickEvent(director, 'raidPlayerNoticeEvent', true)

    getWorldManager():changeZoneContent(player, contentArea, entry.x, entry.y, entry.z, entry.rot, entry.spawnType)
end

-- Creates the raid area for the speaker and its party and warps the speaker
-- in; the party follows natively. createArea, when given, makes the area (the
-- quest route); otherwise the speaker's zone does. Helpers are rechecked
-- against the raid's level and class unless skipRecheck is set, which only the
-- GM command does.
function raid.enter(key, player, entrants, createArea, skipRecheck)
    local def = raid.defs[key]
    if not skipRecheck and not entrantsStillMeet(player, def, entrants) then
        player:sendGameMessage(getWorldMaster(), text.PARTY_REQUIREMENTS, bahamut.messageType.SYSTEM,
            def.contentId, def.minLevel, def.partySize)
        return false
    end

    raid.forgetOwnerClears(player, player:getID())
    local contentArea
    if createArea ~= nil then
        contentArea = createArea(player, entrants)
    elseif #entrants > 0 then
        contentArea = player:getZone():createPartyContentArea(player, entrants, def.partySize,
            raidPath, def.actor, def.areaName, def.director, def.zoneId)
    else
        contentArea = player:getZone():createContentArea(player, raidPath, def.actor, def.areaName,
            def.director, def.zoneId)
    end

    if contentArea == nil then
        return false
    end

    raid.arrive(player, contentArea, def.contentId, def.entry)
    return true
end

-- The guide's talk: askEnterInstanceRaid (52045, Yes/No) for each raid in
-- turn; the first Yes enters. A raid the party does not meet is skipped,
-- except the last, whose refusal is shown.
function raid.offer(player, keys)
    for i, key in ipairs(keys) do
        local last = i == #keys
        local entrants = raid.getEntrants(player, key, not last)
        if entrants ~= nil then
            local answer = callClientFunction(player, 'askEnterInstanceRaid', raid.defs[key].contentId)
            if answer == true or answer == 1 then
                player:endEvent()
                raid.enter(key, player, entrants)
                return
            end
        end
    end

    player:endEvent()
end

-- The clear of a raid with a coffer, by its coffer's and exit's actor ids.
-- The objects are the owner's content actors, but a participant's talk runs
-- in its own session, so the run is found by the object, not the area.
raid.clearObjects = raid.clearObjects or {}

local function spawnClearObject(run, area, classId, uniqueId, offset)
    local centre = raid.defs[run.key].centre
    local object = area:spawnActor(classId, uniqueId, centre.x + offset.x, centre.y, centre.z + offset.z,
        clearObjectRotation)
    if object == nil or object.actorId == nil then
        return
    end

    run.objectIds[#run.objectIds + 1] = object.actorId
    raid.clearObjects[object.actorId] = run
end

-- The coffer and exit go with the clear; left standing they show up in the
-- owner's next run of the raid.
local function forgetClear(run)
    run.closed = true
    for _, actorId in ipairs(run.objectIds) do
        raid.clearObjects[actorId] = nil
        getWorldManager():despawnActor(actorId)
    end

    run.objectIds = {}
end

-- A new entry closes any clear its owner left open. An owner who took the
-- exit ended the event holdClear waits in, so that area is finished here: an
-- unfinished area keeps its owner "in content" and refuses the next entry.
function raid.forgetOwnerClears(player, ownerId)
    local runs = {}
    for _, run in pairs(raid.clearObjects) do
        if run.ownerId == ownerId then runs[run] = true end
    end

    for run in pairs(runs) do
        if not run.closed and run.ownerLeft then
            local area = player:getZone():getContentArea(run.areaId)
            if area ~= nil then
                area:contentFinished()
            end
        end

        forgetClear(run)
    end
end

-- The owner's way out: the director's notice event again for clearEvent, then
-- the warp. clearEvent orders the raid's leaving desktop, which holds the HUD
-- up over a later scene, so a closing scene plays before it.
local function closeClear(run, player)
    kickEventContinue(player, run.directorId, 'raidPlayerNoticeEvent', false)
    if run.onClear ~= nil then
        run.onClear(player)
    end

    callClientFunction(player, 'clearEvent')
    player:endEvent()
end

-- cofferLootCount different items of the raid's loot set, drawn once per clear.
function raid.drawCofferLoot(def)
    local pool = {}
    for _, itemId in ipairs(raid.lootSets[def.lootSet] or {}) do
        pool[#pool + 1] = itemId
    end

    local loot = {}
    while #loot < raid.cofferLootCount and #pool > 0 do
        loot[#loot + 1] = table.remove(pool, math.random(#pool))
    end

    return #loot > 0 and loot or nil
end

local function areaOfDirector(player, director)
    local areaId = director.contentAreaId
    return areaId ~= nil and player:getZone():getContentArea(areaId) or nil
end

-- The kill is announced at once; the closing waits for the death to play out.
local function announceClear(player, area)
    if area ~= nil then
        area:sendGameMessage(getWorldMaster().actorId, objectivesCompleteText, bahamut.messageType.SYSTEM)
    end

    player:changeMusic(bahamut.musicMode.IMMEDIATE, fanfareTrack)
end

-- A win with a coffer: the coffer and the exit go up. After clearExitSeconds
-- the area finishes, which returns the participants still inside, and the
-- owner, if still there, gets clearEvent and the warp. An owner who takes the
-- exit first leaves the others the rest of the wait [DESIGN].
local function holdClear(key, player, director, onClear)
    local areaId = director.contentAreaId
    local area = areaOfDirector(player, director)
    if area == nil then
        return false
    end

    local def = raid.defs[key]
    local run =
    {
        key = key,
        ownerId = player:getID(),
        areaId = areaId,
        directorId = director.actorId,
        onClear = onClear,
        objectIds = {},
        opened = {},
        loot = raid.drawCofferLoot(def),
        ownerLeaving = false,
        ownerLeft = false,
        closed = false,
    }
    -- The owner keeps the clear without opening the coffer: the clear gates
    -- Extreme, and the content area holds no handle to the others.
    player:setCharVar(clearVar(key), 1)
    spawnClearObject(run, area, def.cofferClass or cofferClass, 'InstanceRaidTreasureBox', cofferOffset)
    spawnClearObject(run, area, exitClass, 'InstanceRaidExit', exitOffset)
    announceClear(player, area)
    sendSignal(memberSignalName('clear', key, run.ownerId))

    wait(clearExitSeconds)
    local waited = 0
    while run.ownerLeaving and not run.ownerLeft and waited < exitPromptGraceSeconds do
        wait(1)
        waited = waited + 1
    end

    -- A new entry by the owner closed this clear; its raid is no longer theirs to end.
    if run.closed then
        return true
    end

    run.closed = true
    sendSignal(memberSignalName('close', key, run.ownerId))
    if run.ownerLeft then
        area = player:getZone():getContentArea(run.areaId)
        if area ~= nil then
            area:contentFinished()
        end
    else
        run.ownerLeft = true
        closeClear(run, player)
        raid.exit(key, player:getZone():getContentArea(run.areaId), 'clear', player)
    end

    forgetClear(run)
    return true
end

-- The coffer's talk (InstanceRaidTreasureBox): the party's loot on the first
-- open, and the clear reward once for each player who opens it.
function raid.openCoffer(player, npc)
    local run = raid.clearObjects[npc.actorId]
    if run == nil or run.closed then
        return
    end

    -- Every open asks: the native side releases a coffer's loot only once, and
    -- an open it refused (a party world has not confirmed yet) leaves it for the next.
    if run.loot ~= nil then
        player:releaseCofferLoot(run.loot)
    end

    local playerId = player:getID()
    if run.opened[playerId] then
        return
    end

    run.opened[playerId] = true
    raid.reward(run.key, player)
    if npc.playAnimation ~= nil then
        npc:playAnimation(cofferOpenAnimation)
    end
end

-- The exit's talk (InstanceRaidExit): askExit asks 52042 with Yes and No, and
-- a Yes warps out only this player. Only the owner gets clearEvent: the
-- director's notice event runs in the owner's session.
function raid.useExit(player, npc)
    local run = raid.clearObjects[npc.actorId]
    if run == nil or run.closed then
        player:endEvent()
        return
    end

    local def = raid.defs[run.key]
    local isOwner = player:getID() == run.ownerId
    if isOwner then
        run.ownerLeaving = true
    end

    local answer = callClientFunction(player, 'askExit', def.contentId)
    player:endEvent()
    if isOwner then
        run.ownerLeaving = false
    end

    if (answer ~= true and answer ~= 1) or run.closed then
        return
    end

    player:setCharVar(clearVar(run.key), 1)
    if isOwner then
        run.ownerLeft = true
        closeClear(run, player)
    elseif raid.membersAwaitingClose[player:getID()] then
        sendSignal(memberSignalName('close', run.key, run.ownerId))
        return
    end

    raid.warp(raid.defs[run.key], player)
end

-- The raid director's notice event: the opening (music, weather, the raid's
-- scene and its clock), then the outcome the encounter signals. onClear runs
-- after a clear, before clearEvent and the exit (the quest route plays its
-- closing scene and advances its quest there).
-- The opening plays the same for the owner and a party member. startEvent
-- takes extra arguments after its event type when a route needs them.
function raid.runOpening(player, def, owner, ...)
    local start = player:getServerTime()
    player:changeMusic(bahamut.musicMode.FADE_IN, def.music)
    player:getZone():setWeather(bahamut.weather.PRIMAL, 1, player, false)
    callClientFunction(player, 'startEvent', def.cutscene, owner, true, def.contentId,
        start, start + def.limitSeconds, 0, ...)
    player:changeMusic(bahamut.musicMode.IMMEDIATE, def.battleMusic)
    player:endEvent()
end

-- The failure line the raid event shows before the exit.
function raid.showFailure(player, director, reason)
    kickEventContinue(player, director, 'raidPlayerNoticeEvent', false)
    callClientFunction(player, 'failedEvent', failedEventReasons[reason] or failedEventReasons.ko)
    player:endEvent()
end

-- A route with no raid.defs row (the quest route of itKillsWithFire) passes options:
--   def              the route's definition in place of raid.defs[key]
--   signals          { clear, fail }: fixed signal names the encounter raises. Without
--                    them each owner has signals of their own and a serial per run,
--                    and the owner relays the outcome to party members.
--   pendingFailures  reasons of the failures raised, by owner id, in place of the raid's
--   startArgs        function(owner) returning extra startEvent arguments
--   record           false to leave the clear unrecorded and unpaid
--   holdSeconds      the hold after a clear without a coffer; set, it also makes a member
--                    hold that long instead of waiting for the owner's close
--   announce         true to announce the clear and play the fanfare before the hold
--   stale            function() true once the quest run changed; checked after every yield
--   onClear          the closing scene, for the owner and for members
--   afterClear       runs after clearEvent, before the warp
-- A party member follows the owner's outcome in its own session: the failure or the
-- clear's close shows on its own notice event, then it leaves by the raid's exit.
function raid.runMemberOutcome(key, player, director, options)
    options = options or {}
    local def = options.def or raid.defs[key]
    local ownerId = director.ownerId
    if ownerId == nil and options.signals == nil then
        return
    end

    local playerId = player:getID()
    local signals = options.signals or
        {
            clear = memberSignalName('clear', key, ownerId),
            fail = memberSignalName('fail', key, ownerId),
        }
    local fired = waitForSignalOr(signals.clear, signals.fail)
    if fired == signals.fail then
        local pending = options.pendingFailures
        raid.showFailure(player, director, pending and pending[ownerId] or 'ko')
        raid.warp(def, player)
        return
    end

    -- Every member keeps the clear: it gates the next version of the raid.
    if options.record ~= false then
        player:setCharVar(clearVar(key), 1)
    end

    player:changeMusic(bahamut.musicMode.IMMEDIATE, fanfareTrack)
    if options.holdSeconds ~= nil then
        wait(options.holdSeconds)
    else
        raid.membersAwaitingClose[playerId] = true
        waitForSignal(memberSignalName('close', key, ownerId))
        raid.membersAwaitingClose[playerId] = nil
    end

    kickEventContinue(player, director, 'raidPlayerNoticeEvent', false)
    if options.onClear ~= nil then
        options.onClear(player)
    end

    callClientFunction(player, 'clearEvent')
    player:endEvent()
    if options.afterClear ~= nil then
        options.afterClear(player)
    end

    raid.warp(def, player)
end

function raid.runNotice(key, player, director, eventName, owner, onClear, options)
    options = options or {}
    local def = options.def or raid.defs[key]
    if eventName ~= 'raidPlayerNoticeEvent' then
        player:endEvent()
        return
    end

    local function stale()
        return options.stale ~= nil and options.stale()
    end

    owner = owner or getStaticActorById(bahamut.actorId.QUEST_MASK + (def.cutsceneQuest or 0))
    if options.startArgs ~= nil then
        raid.runOpening(player, def, owner, options.startArgs(owner))
    else
        raid.runOpening(player, def, owner)
    end

    if director.isPartyParticipant then
        raid.runMemberOutcome(key, player, director, options)
        return
    end

    if stale() then
        return
    end

    local ownerId = player:getID()
    local relay = options.signals == nil
    local clearSignal, failSignal
    if relay then
        local serialKey = key .. ':' .. ownerId
        raid.runSerials[serialKey] = (raid.runSerials[serialKey] or 0) + 1
        clearSignal = clearSignalName(key, ownerId)
        failSignal = signalName('fail', key, ownerId)
    else
        clearSignal, failSignal = options.signals.clear, options.signals.fail
    end

    local fired = waitForSignalOr(clearSignal, failSignal)
    if stale() then
        return
    end

    if fired == failSignal then
        if relay then
            sendSignal(memberSignalName('fail', key, ownerId))
        end

        local pending = options.pendingFailures or raid.pendingFailures[key] or {}
        local reason = pending[ownerId] or 'ko'
        pending[ownerId] = nil
        raid.showFailure(player, director, reason)
        raid.leave(def, nil, reason, player, true)
        return
    end

    if def.coffer and holdClear(key, player, director, onClear) then
        return
    end

    if options.record ~= false then
        raid.reward(key, player)
    end

    if relay then
        sendSignal(memberSignalName('clear', key, ownerId))
    end

    if options.announce then
        announceClear(player, areaOfDirector(player, director))
    end

    wait(options.holdSeconds or clearHoldSeconds)
    if stale() then
        return
    end

    if relay then
        sendSignal(memberSignalName('close', key, ownerId))
    end

    kickEventContinue(player, director, 'raidPlayerNoticeEvent', false)
    if stale() then
        return
    end

    -- A closing scene plays before clearEvent: clearEvent orders the raid's
    -- leaving desktop, which holds the HUD up over a later scene.
    onClear = onClear or options.onClear
    if onClear ~= nil then
        onClear(player)
    end

    callClientFunction(player, 'clearEvent')
    player:endEvent()
    if stale() then
        return
    end

    if options.afterClear ~= nil then
        options.afterClear(player)
    end

    raid.leave(def, nil, 'clear', player)
end

-- A director script for a guide-entered raid: the notice event and nothing else.
function raid.newDirector(key)
    local director = Director:new(raid.defs[key].director)
    director.main = function(thisDirector)
    end

    director.onEventStarted = function(player, thisDirector, eventName)
        raid.runNotice(key, player, thisDirector, eventName)
    end

    return director
end

return raid
