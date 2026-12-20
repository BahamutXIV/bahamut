-----------------------------------
-- Command: Chocobo Ride
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, isGoobbue)
    if player:getMountState() == bahamut.mountState.NONE and
        player:getState() ~= bahamut.actorState.MOUNTED then
        local worldMaster = getWorldMaster()

        if isGoobbue ~= true then
            player:changeMusic(bahamut.musicMode.FADE_IN, bahamut.musicSong.EORZEA_DE_CHOCOBO)
            player:sendGameMessage(player, worldMaster, bahamut.gameMessage.CHOCOBO_CALLED, bahamut.messageType.SYSTEM)
            player:setMountState(bahamut.mountState.CHOCOBO)
        else
            player:changeMusic(bahamut.musicMode.FADE_IN, bahamut.musicSong.THE_RIDERS_BOON)
            player:sendGameMessage(player, worldMaster, bahamut.gameMessage.GOBBUE_CALLED, bahamut.messageType.SYSTEM)
            player:setMountState(bahamut.mountState.GOOBBUE)
        end

        player:changeState(bahamut.actorState.MOUNTED)
    else
        player:resetMusic()

        local worldMaster = getWorldMaster()

        if player.rentalExpireTime ~= 0 then
            player:sendGameMessage(player, worldMaster, bahamut.gameMessage.DISMOUNT, bahamut.messageType.SYSTEM) -- You dismount.
        else
            if player:getMountState() == bahamut.mountState.CHOCOBO then
                player:sendGameMessage(player, worldMaster, bahamut.gameMessage.DISMOUNT_NAMED, bahamut.messageType.SYSTEM)  -- You dismount X.
            else
                player:sendGameMessage(player, worldMaster, bahamut.gameMessage.DISMOUNT_GOBBUE, bahamut.messageType.SYSTEM) -- You dismount your Gobbue.
            end
        end

        player:setMountState(bahamut.mountState.NONE)
        player:changeState(bahamut.actorState.PASSIVE)
    end

    player:endEvent()
end

return commandObject
