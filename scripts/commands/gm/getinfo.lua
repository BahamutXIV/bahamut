-----------------------------------
-- func: getinfo
-- desc: Prints the selected target's position, actor id, class name and class id.
-----------------------------------

---@type BahamutGmCommand
local commandObject = {}

commandObject.cmdprops =
{
    permission = 1,
    parameters = '',
}

function commandObject.onTrigger(player)
    local target = player:getCursorTarget()
    if target == nil then
        bahamut.gmCommands.error(player, 'getinfo', 'Select a target first.')
        return
    end

    local pos = target:getPos()
    bahamut.gmCommands.info(player, 'getinfo',
        string.format('Position (XYZ-O): %.3f, %.3f, %.3f - %.3f', pos[0], pos[1], pos[2], pos[3]))
    bahamut.gmCommands.info(player, 'getinfo', string.format('Actor ID: 0x%X', target:getID()))
    bahamut.gmCommands.info(player, 'getinfo', string.format('Class Name: %s', target.className))
    bahamut.gmCommands.info(player, 'getinfo', string.format('Class ID: %d', target:getActorClassId()))
end

return commandObject
