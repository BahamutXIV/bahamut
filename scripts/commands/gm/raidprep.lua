-----------------------------------
-- func: raidprep <ifrit_normal> [maelstrom|adder|flames]
-- desc: Sets the caller up at a raid's quest step as if they had played to it. ifrit_normal: It Kills with Fire at the raid step, enlisted, both earlier company quests done, crystals and the Inferno Flambeau held. The company applies when the caller has none (default Maelstrom).
-----------------------------------
---@type BahamutGmCommand
local commandObject    = {}
commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}
local fail             = bahamut.gmCommands.usageReporter('raidprep', '<ifrit_normal> [maelstrom|adder|flames]')

local ifritNormalRaid  = bahamut.gmCommands.IFRIT_NORMAL_RAID

local companyByAlias   =
{
    maelstrom = bahamut.grandCompany.MAELSTROM,
    adder = bahamut.grandCompany.TWIN_ADDER,
    flames = bahamut.grandCompany.IMMORTAL_FLAMES,
}

function commandObject.onTrigger(player, argument)
    local key, companyText
    if argument ~= nil then
        key, companyText = string.match(argument, '^%s*(%S+)%s*(%S*)%s*$')
    end

    if key == nil then
        fail(player, 'A raid key is required.')
        return
    end

    if string.lower(key) ~= ifritNormalRaid then
        fail(player, string.format('Unknown raid key "%s".', key))
        return
    end

    local company = bahamut.grandCompany.MAELSTROM
    if companyText ~= nil and companyText ~= '' then
        company = companyByAlias[string.lower(companyText)]
        if company == nil then
            fail(player, string.format('Unknown grand company "%s".', companyText))
            return
        end
    end

    if player:getContentGroupId() ~= 0 or player:getPrivateArea() ~= nil then
        fail(player, 'Leave the duty or private area first.')
        return
    end

    local questId, refusal = bahamut.gmCommands.prepareIfritRaid(player, company)
    if questId == nil then
        fail(player, 'It Kills with Fire could not be set up: ' .. tostring(refusal) .. '.')
        return
    end

    bahamut.gmCommands.info(player, 'raidprep',
        string.format('Quest %d is at the raid step. Speak to Louisoix or use !raid ifrit_normal.', questId))
end

return commandObject
