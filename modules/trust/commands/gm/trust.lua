-----------------------------------
-- func: trust
-- func: trust list
-- func: trust hire <persona> [class]
-- func: trust class <persona> <class>
-- func: trust dismiss <persona|all>
-- func: trust order <persona|all> <attack|heel|stay|guard [radius]|release>
-- func: trust party
-- func: trust off
-- func: trust spawn <account> | <name> | <class> | <level> [| <job>]
-- func: trust ids
-- func: trust clear
-- desc: Lists, hires, retrains, orders and dismisses companions. order tells a companion to attack your target, heel, stay, guard its spot or go back to following. A persona is a first or full name; a class or job is a name or abbreviation such as GLA or PLD. party hires six companions as jobs; off dismisses them all. spawn, ids and clear need GM level 3: spawn summons a trust from a saved character, ids lists the actor ids of the caller's trusts and clear dismisses every trust.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 0,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter(
    'trust', '[list | hire <persona> [class] | class <persona> <class> | dismiss <persona|all> | order <persona|all> <attack|heel|stay|guard [radius]|release> | party | off | spawn <account> | <name> | <class> | <level> [| <job>] | ids | clear]')

function commandObject.onTrigger(player, argument)
    local service = bahamut.trust and bahamut.trust.service
    if not service then
        bahamut.gmCommands.error(player, 'trust', 'The trust module is not loaded.')
        return
    end

    local problem = service.run(player, argument)
    if problem then
        fail(player, problem)
    end
end

return commandObject
