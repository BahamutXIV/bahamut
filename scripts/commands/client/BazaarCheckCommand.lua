-----------------------------------
-- Command: Bazaar Check
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

-- [CL] Operand five is the target. The client command class opens the seller
-- setup for the player itself (processSetupBazaar) and the inspect list for
-- another player in the same zone (processChackBazaar); the inspected list then
-- arrives through the client's item package request for that player.
function commandObject.onEventStarted(player, actor, triggerName, arg1, arg2, arg3, arg4, bazaarActorId)
    bazaarActorId = bahamut.eventActor.idOf(bazaarActorId)
    if type(bazaarActorId) == 'number' then
        if bazaarActorId == player:getID() then
            callClientFunction(player, 'processSetupBazaar', player)
        elseif player:isBazaarInspectTarget(bazaarActorId) then
            callClientFunction(player, 'processChackBazaar', player)
        end
    end

    player:endEvent()
end

return commandObject
