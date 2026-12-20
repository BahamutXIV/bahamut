function onEventStarted(player, npc)
    player:addQuest('Etc5g0')
    npc:setQuestGraphic(player, 0x0)

    local Pfarahr = getWorldManager():getActorInWorldByUniqueId('Pfarahr')
    if Pfarahr ~= nil then
        Pfarahr:setQuestGraphic(player, 0x2)
    end

    player:endEvent()
end
