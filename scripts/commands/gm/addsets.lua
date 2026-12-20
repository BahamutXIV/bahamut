-----------------------------------
-- func: addsets <job|all>
-- desc: Adds a job's artifact armor and relic weapon to the caller's inventory.
-----------------------------------

---@type BahamutGmCommand
local commandObject = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail = bahamut.gmCommands.usageReporter('addsets', '<job name, abbreviation, or id|all>')

local function allJobIds()
    local jobIds = {}
    for jobId in pairs(bahamut.jobName) do
        jobIds[#jobIds + 1] = jobId
    end

    table.sort(jobIds)
    return jobIds
end

-- Returns the item ids of the jobs' sets, or nil after reporting the refusal.
local function collectItems(player, jobIds)
    local itemIds = {}
    for _, jobId in ipairs(jobIds) do
        local jobSet = bahamut.jobGearSets[jobId]
        local label  = bahamut.jobName[jobId][2]
        if jobSet == nil then
            bahamut.gmCommands.error(player, 'addsets', string.format('No gear set is defined for %s.', label))
            return nil
        end

        for _, group in ipairs({ jobSet.artifact, jobSet.relic }) do
            for _, piece in ipairs(group) do
                if bahamut.itemLookup.resolveInCategory(piece.itemId, 'Normal/') == nil then
                    bahamut.gmCommands.error(player, 'addsets',
                        string.format('The %s gear set names unknown item %d.', label, piece.itemId))
                    return nil
                end

                itemIds[#itemIds + 1] = piece.itemId
            end
        end
    end

    return itemIds
end

function commandObject.onTrigger(player, value)
    if value == nil or value == '' then
        fail(player, 'A job or "all" is required.')
        return
    end

    local jobIds
    local setLabel
    if bahamut.nameKey(value) == 'ALL' then
        jobIds   = allJobIds()
        setLabel = string.format('the artifact sets and relics for %d jobs', #jobIds)
    else
        local _, jobId, row = bahamut.gmCommands.resolveClassJob(value)
        if jobId == nil or jobId == 0 then
            fail(player, string.format('Unknown job "%s". A job is required, not a base class.', value))
            return
        end

        jobIds   = { jobId }
        setLabel = string.format('the %s artifact set and relic', row[2])
    end

    local itemIds = collectItems(player, jobIds)
    if itemIds == nil then
        return
    end

    -- One batch call: the inventory accepts every item or none.
    local result = player:getItemPackage(bahamut.inventoryLocation.NORMAL):addItems(itemIds)
    if result == bahamut.invError.SUCCESS then
        bahamut.gmCommands.info(player, 'addsets', string.format('Added %s: %d items.', setLabel, #itemIds))
    elseif result == bahamut.invError.FULL then
        bahamut.gmCommands.error(player, 'addsets',
            string.format('The inventory has no room for %d items; nothing was added.', #itemIds))
    elseif result == bahamut.invError.ALREADY_HAS_UNIQUE then
        bahamut.gmCommands.error(player, 'addsets',
            'The inventory already holds a unique item from this set; nothing was added.')
    else
        bahamut.gmCommands.error(player, 'addsets', 'The inventory could not accept the set; nothing was added.')
    end
end

return commandObject
