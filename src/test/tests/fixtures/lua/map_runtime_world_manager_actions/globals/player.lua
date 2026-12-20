function onLogin(player, target)
    local worldManager = getWorldManager()
    local destination = worldManager:getPCInWorld('Naoki')
    worldManager:movePlayerToActor(player, destination)
    destination:raise()
    worldManager:spawnAmbientMob(123)
    worldManager:despawnAmbientMob(123)
end
