-----------------------------------
-- func: geteffects [actor]
-- desc: Lists the status effects of a named player, the selected target, or the caller.
-----------------------------------

---@type BahamutGmCommand
local commandObject = {}

commandObject.cmdprops =
{
    permission = 1,
    parameters = 's',
}

function commandObject.onTrigger(player, argument)
    local targetName = string.match(argument or '', '^%s*(.-)%s*$')
    local target, refusal
    if targetName ~= '' then
        target, refusal = bahamut.gmCommands.resolveLocalPlayer(player, targetName)
        if target == nil then
            bahamut.gmCommands.error(player, 'geteffects', refusal)
            return
        end
    else
        target = player:getCursorTarget() or player
    end

    local statusEffects = target.statusEffects
    if statusEffects == nil or statusEffects.getEffects == nil then
        bahamut.gmCommands.error(player, 'geteffects',
            string.format('%s has no status effects to list.', target:getName()))
        return
    end

    local effects = statusEffects:getEffects()
    if #effects == 0 then
        bahamut.gmCommands.info(player, 'geteffects', string.format('%s has no status effects.', target:getName()))
        return
    end

    bahamut.gmCommands.info(player, 'geteffects',
        string.format("%s's status effects: %d", target:getName(), #effects))
    for _, effect in ipairs(effects) do
        bahamut.gmCommands.info(player, 'geteffects', string.format(
            'Effect %d (status %d): tier %d, magnitude %.14g, remaining %.1fs, next tick %.1fs, source 0x%X',
            effect.id, effect.statusId, effect.tier, effect.magnitude,
            effect.remainingMs / 1000, effect.nextTickMs / 1000, effect.sourceActorId))
    end
end

return commandObject
