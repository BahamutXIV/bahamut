-----------------------------------
-- func: setmodel <model> <slot> [player]
-- desc: Sets one appearance slot on the caller or named player.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}


local fail = bahamut.gmCommands.usageReporter('setmodel', '<model> <slot> [player]')

function commandObject.onTrigger(player, argument)
    local modelText, slotText, targetName
    if argument ~= nil then
        modelText, slotText, targetName = string.match(argument, '^%s*(%S+)%s+(%S+)%s*(.-)%s*$')
    end

    if targetName == '' then
        targetName = nil
    end

    if modelText == nil then
        fail(player, 'A model and a slot are required.')
        return
    end

    local model = tonumber(modelText)
    local slot = tonumber(slotText)
    if model == nil or not bahamut.utils.isFinite(model) or model < 0 or model > bahamut.utils.MAX_UINT32
        or model ~= math.floor(model)
        or slot == nil or slot < 0 or slot > 27 or slot ~= math.floor(slot) then
        fail(player, string.format(
            'Model must be a whole number from 0 to %d and slot a whole number from 0 to 27 '
            .. '(got model "%s", slot "%s").',
            bahamut.utils.MAX_UINT32, modelText, slotText))
        return
    end

    local target, problem = bahamut.gmCommands.resolvePlayer(player, targetName,
        bahamut.gmCommands.targetMode.SELF)
    if target == nil then
        fail(player, problem)
        return
    end

    target:graphicChange(slot, model)
    target:sendAppearance()
    bahamut.gmCommands.info(player, 'setmodel',
        string.format("Set %s's appearance slot %d to model %d.", target:getName(), slot, model))
end

return commandObject
