-----------------------------------
-- Template: Normal Retainer
-----------------------------------

-- Client event contracts: docs/scripting/client-event-functions.md

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, retainer, triggerName)
    -- The client's push trigger fires when the player walks out of the retainer's
    -- circle; only a talk opens the menu.
    if triggerName == 'outChara' then
        player:endEvent()
        return
    end

    while true do
        local choice = callClientFunction(player, 'eventTalkRetainerMenu', 1)
        if choice == 1 then
            bahamut.retainer.doItemTrade(player, retainer)
        elseif choice == 2 then
            bahamut.retainer.doBazaar(player, retainer)
        elseif choice == 7 then
            bahamut.retainer.showMannequin(player)
        elseif choice == 3 then
            -- Native code refuses while any package holds an item or gil, then
            -- deletes the retainer's rows in one transaction.
            local released = player:releaseRetainer()
            if type(released) == 'table' and released.applied == true then
                player:despawnRetainer()
                break
            end
        elseif choice == 5 then
            -- Return the retainer to the bell.
            player:despawnRetainer()
            break
        else
            break
        end
    end

    player:endEvent()
end

return entity
