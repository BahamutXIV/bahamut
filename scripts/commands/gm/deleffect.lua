-----------------------------------
-- func: deleffect [player] <effect>
-- desc: Removes a numeric status effect from the caller or named player.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('deleffect', '[player] <effect>')

function commandObject.onTrigger(player, argument)
    local args = {}
    if argument ~= nil then
        for value in string.gmatch(argument, '%S+') do
            table.insert(args, value)
        end
    end

    if args[1] == nil then
        fail(player, 'An effect id is required.')
        return
    end

    local target = player
    local effectText = args[1]
    if #args > 1 then
        effectText = args[#args]
        local targetName = table.concat(args, ' ', 1, #args - 1)
        target = getWorldManager():getPCInWorld(targetName)
        if target == nil then
            fail(player, bahamut.gmCommands.playerNotFound(targetName))
            return
        end
    end

    local effectId, problem = bahamut.gmCommands.parseEffectId(effectText)
    if effectId == nil then
        fail(player, problem)
        return
    end

    target:removeStatusEffect(effectId)
    bahamut.gmCommands.info(player, 'deleffect',
        string.format('Removed effect %d from %s.', effectId, target:getName()))
end

return commandObject
