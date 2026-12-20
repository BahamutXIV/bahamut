-----------------------------------
-- Command: Content
-- The director's content command, such as Detect. The target comes last, as
-- for the other targeted commands.
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

-- Order of the variation, sub-variation and spare arguments.
function commandObject.onEventStarted(player, command, triggerName, variation, subVariation, arg1, arg2, targetActorId)
    if bahamut.guildleve.handleContentCommand == nil
        or not bahamut.guildleve.handleContentCommand(player, bahamut.eventActor.idOf(targetActorId)) then
        player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.M32_COMMAND_CANNOT_PERFORMED_RIGHT_NOW,
            bahamut.messageType.SYSTEM)
    end

    player:endEvent()
end

function commandObject.onEventUpdate(player, npc)
end

return commandObject
