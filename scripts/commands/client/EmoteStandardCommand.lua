-----------------------------------
-- Command: Emote Standard
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, emoteId, showText, arg2, arg3, targetId)
    targetId = bahamut.eventActor.idOf(targetId)

    if targetId == nil then
        targetId = 0
    end

    if player:getState() == 0 or player:getState() == 11 or player:getState() == 13 then
        local emote = bahamut.emoteData[emoteId]
        if emote ~= nil then
            if showText == 1 then
                player:doEmote(targetId, emote.animId, emote.descId)
            else
                player:doEmote(targetId, emote.animId, 10105)
            end
        else
            bahamut.log.warn(string.format('EmoteStandardCommand: no emote data for id %s', tostring(emoteId)))
            player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', 'That emote is not available.')
        end
    end

    player:endEvent()
end

return commandObject
