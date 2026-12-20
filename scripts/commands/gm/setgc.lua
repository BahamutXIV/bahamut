-----------------------------------
-- func: setgc [<0|1|2|3|maelstrom|adder|flames> <rank> [player]]
-- desc: Sets the caller's or an online player's grand company and rank. Called bare, prints the caller's company and ranks.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

-- Maps the lowercase text typed for the command to a grand company enum value.
local companyByAlias   =
{
    maelstrom = bahamut.grandCompany.MAELSTROM,
    adder = bahamut.grandCompany.TWIN_ADDER,
    flames = bahamut.grandCompany.IMMORTAL_FLAMES,
}

local fail             = bahamut.gmCommands.usageReporter('setgc', '<0|1|2|3|maelstrom|adder|flames> <rank> [player]')

function commandObject.onTrigger(player, argument)
    if argument == nil or argument:match('^%s*$') then
        bahamut.gmCommands.info(player, 'setgc',
            string.format('Company %d; ranks: Maelstrom %d, Adder %d, Flames %d.',
                player.gcCurrent, player.gcRankLimsa, player.gcRankGridania, player.gcRankUldah))
        return
    end

    local companyText, rankText, targetName = argument:match('^%s*(%S+)%s+(%S+)%s*(.-)%s*$')
    if companyText == nil then
        fail(player, 'A grand company and a rank are required.')
        return
    end

    local company = companyByAlias[string.lower(companyText)] or tonumber(companyText)
    local rank = tonumber(rankText)
    if company == nil or company < 0 or company > 3 or company ~= math.floor(company) then
        fail(player, string.format('Unknown grand company "%s". Use 0 to 3, maelstrom, adder, or flames.', companyText))
        return
    end

    if rank == nil or bahamut.grandCompany.rankSealCap[rank] == nil then
        fail(player, string.format('Unknown grand company rank "%s".', rankText))
        return
    end

    local target = player
    if targetName ~= '' then
        target = getWorldManager():getPCInWorld(targetName)
        if target == nil then
            fail(player, bahamut.gmCommands.playerNotFound(targetName))
            return
        end
    end

    target:setGrandCompany(company, rank)
    bahamut.gmCommands.info(player, 'setgc',
        string.format('Set %s to company %d, rank %d.', target:getName(), company, rank))
end

return commandObject
