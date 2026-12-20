-----------------------------------
-- func: addeffect [player] <effect> [power] [duration] [tier] [tick]
-- desc: Adds a numeric status effect to the caller or named player.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('addeffect', '[player] <effect> [power] [duration] [tier] [tick]')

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

    local valueStart = 1
    local target = player
    if tonumber(args[1]) == nil then
        while args[valueStart] ~= nil and tonumber(args[valueStart]) == nil do
            valueStart = valueStart + 1
        end

        if args[valueStart] == nil then
            fail(player, 'An effect id is required after the player name.')
            return
        end

        local targetName = table.concat(args, ' ', 1, valueStart - 1)
        target = getWorldManager():getPCInWorld(targetName)
        if target == nil then
            fail(player, bahamut.gmCommands.playerNotFound(targetName))
            return
        end
    end

    local fields, problem = bahamut.gmCommands.parseEffectFields(args, valueStart)
    if fields == nil then
        fail(player, problem)
        return
    end

    target:addStatusEffect(fields.effectId, fields.tier, fields.power, fields.duration, fields.tick)
    bahamut.gmCommands.info(player, 'addeffect',
        string.format('Added effect %d to %s.', fields.effectId, target:getName()))
end

return commandObject
