-----------------------------------
-- Lifts
-- Floor menus of lift NPCs. Each NPC keeps its authored landings.
-----------------------------------

bahamut = bahamut or {}
bahamut.lifts = bahamut.lifts or {}

-- destinations maps a floor choice to { x, y, z, rotation, zoneId }. Any other
-- answer leaves the player where they are.
function bahamut.lifts.askFloor(player, eventName, destinations)
    local floorChoice = callClientFunction(player, eventName, 0)
    local landing = destinations[floorChoice]
    if landing ~= nil then
        callClientFunction(player, eventName, floorChoice)
        getWorldManager():changeZone(player, nil, 0, 15, landing[1], landing[2], landing[3], landing[4], landing[5])
    end
end
