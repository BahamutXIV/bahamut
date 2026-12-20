-----------------------------------
-- func: simulatekill <battle npc actor class id>
-- desc: Sends a battle NPC class kill through active quest logic.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'i',
}

local fail             = bahamut.gmCommands.usageReporter('simulatekill', '<battle npc actor class id>')

function commandObject.onTrigger(player, actorClassId)
    if actorClassId == nil or actorClassId <= 0 then
        fail(player, 'Battle NPC actor class id must be a whole number of at least 1'
            .. bahamut.gmCommands.got(actorClassId) .. '.')
        return
    end

    player:simulateBattleNpcKill(actorClassId)
    bahamut.gmCommands.info(player, 'simulatekill',
        string.format('Requested a simulated kill of battle NPC actor class %d.', actorClassId))
end

return commandObject
