function onBeginLogin(player, target)
end

function onLogin(player)
    -- The player methods are callable functions on the handle and the old
    -- names resolve to nil, not to a no-op.
    _G.TRADE_VOCAB_GET_TRADE_PARTNER_TYPE = type(player.getTradePartner)
    _G.TRADE_VOCAB_GET_OTHER_TRADER_GONE = (player.getOtherTrader == nil) and 1 or 0

    _G.TRADE_VOCAB_CLOSE_TRADE_TRANSACTION_TYPE = type(player.closeTradeTransaction)
    _G.TRADE_VOCAB_FINISH_TRADE_TRANSACTION_GONE = (player.finishTradeTransaction == nil) and 1 or 0
    _G.CHOCOBO_VOCAB_SET_CHOCOBO_APPEARANCE_TYPE = type(player.setChocoboAppearance)
    _G.CHOCOBO_VOCAB_CHANGE_CHOCOBO_APPEARANCE_GONE = (player.changeChocoboAppearance == nil) and 1 or 0
    _G.RETAINER_VOCAB_SPAWN_RETAINER_TYPE = type(player.spawnRetainer)
    _G.RETAINER_VOCAB_SPAWN_MY_RETAINER_GONE = (player.spawnMyRetainer == nil) and 1 or 0

    _G.RETAINER_VOCAB_DESPAWN_RETAINER_TYPE = type(player.despawnRetainer)
    _G.RETAINER_VOCAB_DESPAWN_MY_RETAINER_GONE = (player.despawnMyRetainer == nil) and 1 or 0
    _G.USERDATA_VOCAB_SEND_USER_DATA_TYPE = type(player.sendUserData)
    _G.USERDATA_VOCAB_SEND_DATA_PACKET_GONE = (player.sendDataPacket == nil) and 1 or 0
end
