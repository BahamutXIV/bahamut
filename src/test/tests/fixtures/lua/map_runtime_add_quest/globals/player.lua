function onLogin(player)
    player:addQuest(110005)
    player:addQuest('Etc5g0', true)
    player:addQuest('missing')
    player:addQuest(player:getQuest(110001))
    player:addQuest(getStaticActor('SomeNpc'))
end
