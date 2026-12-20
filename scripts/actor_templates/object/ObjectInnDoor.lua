-----------------------------------
-- Template: Object Inn Door
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    local defaultFst = getStaticActor('DftFst')
    local choice = callClientFunction(player, 'delegateEvent', player, defaultFst, 'defaultTalkWithInn_ExitDoor', nil, nil, nil)

    if choice == 1 then
        getWorldManager():changeZone(player, 1)
    end

    player:endEvent()
end

return entity
