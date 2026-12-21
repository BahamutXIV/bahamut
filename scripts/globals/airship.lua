-----------------------------------
-- Airship Travel
-- Native booking menu and landing exits.
-----------------------------------

bahamut = bahamut or {}

local function getRoutes(actorClassId)
    return bahamut.airship.routes[actorClassId]
end

function bahamut.airship.getRoute(npc, destinationChoice)
    local legs = getRoutes(npc:getActorClassId())
    if legs == nil then
        return nil
    end

    return legs[destinationChoice]
end

-- Returns the dock animation that is running at the given server time, or nil outside its windows.
function bahamut.airship.getDockAnimation(actorName, serverTime)
    local dock = bahamut.airship.dock
    if dock.actors[actorName] ~= true then
        return nil
    end

    local second = serverTime % dock.cycleSeconds
    if second >= dock.arrivalSecond and second < dock.arrivalSecond + dock.windowSeconds then
        return 'stt0'
    end

    if second >= dock.departureSecond and second < dock.departureSecond + dock.windowSeconds then
        return 'end0'
    end

    return nil
end

function bahamut.airship.playDockAnimation(player, npc)
    local animation = bahamut.airship.getDockAnimation(npc.actorName, player:getServerTime())
    if animation ~= nil then
        npc:playBgAnimation(animation)
    end
end

function bahamut.airship.handleEntry(player, npc)
    -- The flight scenes arrive as a notice event that only the native journey may answer.
    if player:getEventName() == bahamut.airship.sceneEventName then
        player:endEvent()
        return
    end

    local classId = npc:getActorClassId()
    local quote = player:airshipCommand('quote', classId, 0)
    if quote.status ~= 'quoted' then
        player:endEvent()
        return
    end

    local choice = callClientFunction(player, 'eventIn', player,
        quote.ticketState, nil, quote.fare)
    if choice == nil then
        player:endEvent()
        return
    end

    if bahamut.airship.getRoute(npc, choice) == nil then
        player:endEvent()
        return
    end

    local booked = player:airshipCommand('book', classId, choice)
    if booked.status == 'refused' then
        callClientFunction(player, 'eventNG', player)
    end

    player:endEvent()
end

function bahamut.airship.handleExit(player, zoneId)
    local exit = bahamut.airship.exits[zoneId]
    if exit == nil then
        callClientFunction(player, 'eventNG', player)
        player:endEvent()
        return
    end

    local confirmed = callClientFunction(player, 'eventOut', player, bahamut.airship.landingExitChoice)
    if confirmed == true or confirmed == 1 then
        getWorldManager():movePlayerInZone(player, exit.x, exit.y, exit.z, exit.rot)
    end

    player:endEvent()
end
