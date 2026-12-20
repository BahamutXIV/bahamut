-----------------------------------
-- Fists of Wind
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onCommandStart(effect, owner, command, actionContainer)
    if command.getCommandType() == bahamut.commandType.WEAPONSKILL then
        command.recastTimeMs = math.floor(command.recastTimeMs * 0.8)
    end
end

function effectObject.onEffectTick(owner, effect)
    bahamut.jobUtils.monk.payFistsUpkeep(owner, effect)
end

return effectObject
