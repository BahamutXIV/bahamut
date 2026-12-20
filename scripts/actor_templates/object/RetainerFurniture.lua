-----------------------------------
-- Template: Retainer Furniture
-----------------------------------

-- Client event contracts: docs/scripting/client-event-functions.md

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    local retainerNumber = callClientFunction(player, 'eventPushStepOpenRetainerMenu')

    if retainerNumber == nil or retainerNumber == 0 then
        player:endEvent()
        return
    end

    callClientFunction(player, 'eventRingBell')
    local retainer = player:spawnRetainer(npc, retainerNumber)

    while true do
        -- Dispatch has no backing state, so the choice stays hidden.

        local choice = callClientFunction(player, 'eventTalkRetainerMenu', false, false)
        if choice == 1 then
            bahamut.retainer.doItemTrade(player, retainer)
        elseif choice == 2 then
            bahamut.retainer.doBazaar(player, retainer)
        elseif choice == 3 then
            -- Use the normal retainer's guarded release policy.
            local released = player:releaseRetainer()
            if type(released) == 'table' and released.applied == true then
                break
            end
        elseif choice == 7 then
            bahamut.retainer.showMannequin(player)
        elseif choice == 8 then
            local region, placeKey = callClientFunction(player, 'eventTalkSelectBazaarStreet', bahamut.market.districtCount)
            local districtCity = bahamut.market.getCityForDistrict(region, placeKey)
            if districtCity == nil then
                break
            end

            -- The bell has no travel or dispatch path, so a valid district changes no state.
            break
        else
            break
        end
    end

    player:despawnRetainer()
    player:endEvent()
end

return entity
