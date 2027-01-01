-----------------------------------
-- Ferry Travel
-- Dock NPC and door entry points of the scheduled crossing. Registration, the
-- departure scene and the landing belong to the native crossing.
-----------------------------------

bahamut = bahamut or {}
bahamut.ferry = bahamut.ferry or {}

-- Notice event the native crossing kicks on the origin attendant.
bahamut.ferry.sceneEventName = 'ferryTravel'

function bahamut.ferry.getRoute(npc)
    return bahamut.ferry.routes[npc:getActorClassId()]
end

-- The boarding attendant of the dock a zone holds, or nil outside a dock zone.
function bahamut.ferry.getAttendantClass(zoneId)
    for actorClassId, route in pairs(bahamut.ferry.routes) do
        if route.originZone == zoneId then
            return actorClassId
        end
    end

    return nil
end

-- Dock door 2 and Lorhzant step a passenger out with the NPC warp arrival type.
local WARP_NPC_SPAWN_TYPE = 10

local function movePlayer(player, position)
    getWorldManager():movePlayerInZone(player, position[1], position[2], position[3], position[4], WARP_NPC_SPAWN_TYPE)
end

-- Registration and the departure scene belong to the native crossing. This
-- only asks for the next sailing.
function bahamut.ferry.board(player, npc)
    if bahamut.ferry.getRoute(npc) ~= nil then
        player:ferryCommand('register', npc:getActorClassId())
    end

    player:endEvent()
end

-- Dock door 1 registers like the counter NPC, outside private areas and docks only.
function bahamut.ferry.enterDock(player, npc)
    local actorClassId = bahamut.ferry.getAttendantClass(npc:getZoneId())
    if actorClassId ~= nil and player:getPrivateArea() == nil then
        local entered = callClientFunction(player, 'eventIn', player)
        if entered == true or entered == 1 then
            player:ferryCommand('register', actorClassId)
        end
    end

    player:endEvent()
end

-- Dock door 2 cancels a registration and steps out. The deck door leaves the ship for the dock.
function bahamut.ferry.leaveDock(player, npc)
    local zoneId = npc:getZoneId()
    local exit = bahamut.ferry.exits[zoneId]
    local onDeck = zoneId == bahamut.zone.STRAIT_OF_MERLTHOR
    if exit == nil and not onDeck then
        player:endEvent()
        return
    end

    local left = callClientFunction(player, 'eventOut', player)
    if left == true or left == 1 then
        if onDeck then
            player:ferryCommand('leave', 0)
        else
            player:ferryCommand('cancel', bahamut.ferry.getAttendantClass(zoneId))
            movePlayer(player, exit)
        end
    end

    player:endEvent()
end

-- Dock ship ports and route-land objects replay the client scheduler windows of a
-- 600 s cycle. The dock ship plays spot in the first half and spin in the second.
-- xivl-decomp:docs/resource/ferry-door-schedulers.md, section "Scripted map-object selectors".
local VISUAL_CYCLE_SECONDS = 600
local DOCK_HALF_SECONDS = 300
local ROUTE_LAND_OUT_END_SECOND = 240
local ROUTE_LAND_IN_START_SECOND = 360

-- Returns the animation a ferry dock ship plays at the given server time and the seconds the
-- clip has already run, or nil for any other actor.
function bahamut.ferry.getDockAnimation(actorName, serverTime)
    if bahamut.ferry.visuals.shipPorts[actorName] ~= true then
        return nil
    end

    local second = serverTime % VISUAL_CYCLE_SECONDS
    if second < DOCK_HALF_SECONDS then
        return 'spot', second
    end

    return 'spin', second - DOCK_HALF_SECONDS
end

-- Returns the route-land animation and optional client offset. An arrival coast starts
-- in its authored idle pose until its approach window opens.
function bahamut.ferry.getRouteLandAnimation(actorName, serverTime)
    local clip = bahamut.ferry.visuals.routeLand[actorName]
    local second = serverTime % VISUAL_CYCLE_SECONDS
    if clip == 'fdot' and second < ROUTE_LAND_OUT_END_SECOND then
        return clip, ROUTE_LAND_OUT_END_SECOND - second
    elseif clip == 'fdin' then
        if second >= ROUTE_LAND_IN_START_SECOND then
            return clip, second - ROUTE_LAND_IN_START_SECOND
        end

        return 'set0'
    end

    return nil
end

-- A viewer who arrives mid-window starts the clip at the offset the client's own scheduler uses.
-- The dock ship sends the scheduler call alone, even at offset zero.
function bahamut.ferry.playDockAnimation(player, npc)
    local animation, offset = bahamut.ferry.getDockAnimation(npc.actorName, player:getServerTime())
    if animation ~= nil then
        npc:playBgAnimation(animation, offset)
    end
end

-- Moving clips send the plain animation first, then the scheduler call. The authored
-- idle pose is instantaneous and only needs a plain animation.
function bahamut.ferry.playRouteLandAnimation(player, npc)
    local animation, offset = bahamut.ferry.getRouteLandAnimation(npc.actorName, player:getServerTime())
    if animation ~= nil then
        if offset == nil then
            npc:playBgAnimation(animation)
        else
            npc:playBgAnimation(animation, offset, true)
        end
    end
end

-- Boarding is a talk topic beside the NPC's own small talk. The staged copy
-- inside a private area offers none.
function bahamut.ferry.registerBoardingTopic(actorClassId)
    bahamut.questDispatch.registerTopic(
        {
            actorClassId = actorClassId,
            staticActor = 'DftSrt',
            check = function(player) return player:getPrivateArea() == nil end,
            onTrigger = bahamut.ferry.board,
        })
end

-- Talk entry for a dock NPC: held quests, the boarding topic and small talk.
-- afterSmallTalk runs once the small talk topic itself was the one played.
function bahamut.ferry.talk(player, npc, afterSmallTalk)
    -- The departure scene arrives as a notice event that only the native crossing may answer.
    if player:getEventName() == bahamut.ferry.sceneEventName then
        player:endEvent()
        return
    end

    if npc.recordGuildleveInteraction then
        npc:recordGuildleveInteraction()
        player:endEvent()
        return
    end

    if bahamut.guildleve.handleDeliveryEvent(player) then
        return
    end

    local zoneId = npc:getZoneId()
    local npcName = npc.actorName
    local smallTalk = bahamut.npc.defaultTalkTopic(zoneId, npcName, true)

    if player:getPrivateArea() ~= nil then
        if not bahamut.questDispatch.tryRouteEvent(player, npc, npcName) then
            bahamut.npc.runDefaultTalk(player, zoneId, npcName)
        end

        player:endEvent()
        return
    end

    if smallTalk ~= nil and afterSmallTalk ~= nil then
        local trigger = smallTalk.onTrigger
        smallTalk.onTrigger = function(...)
            trigger(...)
            afterSmallTalk(player)
        end
    end

    bahamut.questDispatch.tryRouteEvent(player, npc, npcName, smallTalk)
    player:endEvent()
end

-- Lorhzant sees a passenger out of the Limsa docks after his small talk.
function bahamut.ferry.leaveWithLorhzant(player)
    movePlayer(player, bahamut.ferry.lorhzantExit)
end
