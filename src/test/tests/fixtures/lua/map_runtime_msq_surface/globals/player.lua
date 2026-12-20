function onBeginLogin(player, target)
end

function onLogin(player, target)
    local worldManager = getWorldManager()
    local quest = getStaticActor('Man0l1')

    worldManager:warpToPublicArea(player, -42.0, 37.678, 155.694, -1.25)
    worldManager:warpToAetheryte(0x100, 1280001, false)
    worldManager:warpToPosition(player, -764.519, -3.146, 384.154, 1.575)
    worldManager:getArea(133):createDirector('AfterQuestWarpDirector', false)
    player:doEmote(0x200, 7, 21001)
    player:sendGameMessageLocalizedDisplayName(quest, 339, 0x27, 1000015)
end
