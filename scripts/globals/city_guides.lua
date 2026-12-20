-----------------------------------
-- City Guides
-- Each city guide plays its Getting Started menu as fallback talk.
-----------------------------------

bahamut = bahamut or {}
bahamut.cityGuides = bahamut.cityGuides or {}

function bahamut.cityGuides.talk(player, npcName)
    local menu = bahamut.cityGuides.menus[npcName]
    if menu == nil then
        return false
    end

    local guide = getStaticActor(menu.actor)
    local choice = callClientFunction(player, 'delegateEvent', player, guide, menu.start)
    local topic = menu.topics[choice]
    if topic ~= nil then
        callClientFunction(player, 'delegateEvent', player, guide, topic)
    end

    return true
end

return bahamut.cityGuides
