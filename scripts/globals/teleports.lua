-----------------------------------
-- Teleport operations over the destinations in data/teleports.lua.
-----------------------------------

bahamut = bahamut or {}
bahamut.teleport = bahamut.teleport or {}

function bahamut.teleport.to(player, destination, spawnType)
    local dest = bahamut.teleport.destination[destination]
    if dest then
        getWorldManager():changeZone(player, nil, 0, spawnType or bahamut.spawn.ANIM1, dest[1], dest[2], dest[3], dest[4], dest[5])
    end
end

function bahamut.teleport.toAethernet(player, city, destination)
    local dest = bahamut.teleport.aethernetDestinations[city][destination]
    getWorldManager():changeZone(player, nil, 0, bahamut.spawn.NO_ANIM, dest[1], dest[2], dest[3], dest[4], dest[5])
end

function bahamut.teleport.toMarketWard(player, city, rotation)
    local dest = bahamut.teleport.marketWardEntrances[city]
    getWorldManager():changeZone(player, nil, 0, bahamut.spawn.ANIM1, dest[1], dest[2], dest[3], rotation, dest[4])
end

function bahamut.teleport.exitMarketWard(player, city)
    local dest = bahamut.teleport.marketWardExits[city]
    getWorldManager():changeZone(player, nil, 0, bahamut.spawn.ANIM1, dest[1], dest[2], dest[3], dest[4], dest[5])
end

function bahamut.teleport.toCompanyHeadquarters(player, zone)
    getWorldManager():changeZone(player, nil, 0, bahamut.spawn.ANIM1, 160.000, 0.000, -155.000, math.pi, zone)
end

-- Inn exit doors: the default-talk actor and landing of each city's inn.
local innExits =
{
    DftFst = { 59.252, 4.000, -1219.342, 0.852, 155 },
    DftSea = { -444.266, 39.518, 191.000, 1.900, 133 },
    DftWil = { -110.157, 202.000, 171.345, 0.000, 209 },
}

function bahamut.teleport.exitInn(player, defaultActorName)
    local callActor = getStaticActor(defaultActorName)
    local choice = callClientFunction(player, 'delegateEvent', player, callActor, 'defaultTalkWithInn_ExitDoor')

    if choice == 1 then
        local dest = innExits[defaultActorName]
        getWorldManager():changeZone(player, nil, 0, 15, dest[1], dest[2], dest[3], dest[4], dest[5])
    end
end

return bahamut.teleport
