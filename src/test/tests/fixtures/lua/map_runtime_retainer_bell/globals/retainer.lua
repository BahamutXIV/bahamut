bahamut = bahamut or {}
bahamut.retainer = bahamut.retainer or {}

function bahamut.retainer.doItemTrade(player, retainer)
    player:runEventFunction('blockedRetainerItemTrade', retainer)
end

function bahamut.retainer.doBazaar(player, retainer)
    callClientFunction(player, 'eventTalkRetainerItemList', 1)
    callClientFunction(player, 'eventTalkRetainerItemList', 2)
    callClientFunction(player, 'eventTalkRetainerItemList', 3)
end
