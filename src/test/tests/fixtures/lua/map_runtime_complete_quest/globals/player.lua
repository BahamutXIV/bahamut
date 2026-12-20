function onLogin(player)
    player:completeQuest('Etc5g0')
    player:completeQuest(110005)
    player:completeQuest('missing')
    player:completeQuest(player:getQuest(110001))
    player:completeQuest(getStaticActor('SomeNpc'))
end
