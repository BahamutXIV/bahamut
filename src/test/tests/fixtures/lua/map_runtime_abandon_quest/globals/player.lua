function onLogin(player)
    player:abandonQuest('Etc5g0')
    player:abandonQuest(110005)
    player:abandonQuest('missing')
    player:abandonQuest(player:getQuest(110001))
    player:abandonQuest(getStaticActor('SomeNpc'))
end
