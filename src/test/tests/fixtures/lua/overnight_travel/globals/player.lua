local playerHooks = {}

function playerHooks.onLogin(player)
    local world = getWorldManager()
    world:changeZone(player, nil, 0, 2, 1, 2, 3, 4, 133)
    world:changeZone(player, 'PrivateAreaMasterPast', 6, 15,
        -177.767, 189.973, 216.744, 3.118, 209)
    local destination = { nil, 0, 2, 5, 6, 7, 8, 155 }
    world:changeZone(player, unpack(destination, 1, 8))
    world:changeZone(player, 7)
end

return playerHooks
