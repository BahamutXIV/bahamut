function onBeginLogin(player, target)
end

function onLogin(player, target)
    local scriptActor = getWorldManager():getActorInWorldByUniqueId('Pfarahr')
    player:runEventFunction('playScene', 17, 'ok', true, false, nil, scriptActor)
    player:kickEvent(scriptActor, 'noticeEvent', true)
    player:kickEvent(scriptActor, 101, true)
    player:kickEvent(scriptActor, 'noticeEventLower', false)
    player:disengage(0)
    player:endEvent()
    player:endEvent()
    player:setHP(55)
end
