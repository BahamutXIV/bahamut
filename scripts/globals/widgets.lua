-----------------------------------
-- Widgets
-- Tutorial user-data operations shared by quests and directors.
-----------------------------------

bahamut = bahamut or {}
bahamut.widgets = bahamut.widgets or {}

function bahamut.widgets.showTutorialSuccess(player, textId)
    player:sendUserData(2, nil, nil, textId)
end

function bahamut.widgets.openTutorial(player, controllerType, widgetId)
    if controllerType ~= bahamut.controller.GAMEPAD then
        controllerType = bahamut.controller.KEYBOARD
    end

    player:sendUserData(4, nil, nil, controllerType, widgetId)
end

function bahamut.widgets.closeTutorial(player)
    player:sendUserData(5)
end

function bahamut.widgets.startTutorial(player)
    player:sendUserData(9)
end

function bahamut.widgets.endTutorial(player)
    player:sendUserData(7)
end

return bahamut.widgets
