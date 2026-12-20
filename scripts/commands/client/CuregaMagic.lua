-----------------------------------
-- Curega Magic Command
-- Curega is the retail class-path spelling of Curaga; the name binds the
-- client actor class /Command/Game/Magic/CuregaMagic and never renames.
-- Registered battle actions execute through their typed native owner.
-- This client-class fallback closes unsupported requests.
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player)
    player:sendMessage(bahamut.messageType.SYSTEM, '', 'That action is not implemented yet.')
    player:endEvent()
end

return commandObject
