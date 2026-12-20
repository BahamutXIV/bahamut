-----------------------------------
-- func: despawnactor
-- desc: Despawns the selected generic NPC or content actor.
-----------------------------------

---@type BahamutGmCommand
local commandObject = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = '',
}

function commandObject.onTrigger(player)
    local target = player:getCursorTarget()
    if target == nil then
        bahamut.gmCommands.error(player, 'despawnactor', 'Select a generic NPC or content actor first.')
        return
    end

    if target.className == 'Player' or target.className == 'Monster' then
        bahamut.gmCommands.error(player, 'despawnactor', 'This command cannot despawn players or mobs.')
        return
    end

    getWorldManager():despawnActor(target)
    bahamut.gmCommands.info(player, 'despawnactor', 'Requested despawn of the selected actor.')
end

return commandObject
