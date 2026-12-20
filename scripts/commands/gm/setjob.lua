-----------------------------------
-- func: setjob <class or job name, abbreviation, or id>
-- desc: Changes the caller's current FFXIV 1.x class or job.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('setjob', '<class or job name, abbreviation, or id>')

function commandObject.onTrigger(player, value)
    if value == nil or value == '' then
        fail(player, 'A class or job name, abbreviation, or id is required.')
        return
    end

    local classId, jobId, row = bahamut.gmCommands.resolveClassJob(value)
    if classId == nil then
        fail(player, string.format('Unknown class or job "%s".', value))
        return
    end

    player:setClassJob(classId, jobId)
    if jobId == 0 then
        bahamut.gmCommands.info(player, 'setjob',
            string.format('Set current class to %s.', row[2]))
    else
        bahamut.gmCommands.info(player, 'setjob',
            string.format('Set current job to %s (%s) for this session. Job actions come from job quests, or run !addactions %s.',
                row[2], bahamut.className[classId][2], string.lower(row[2])))
    end
end

return commandObject
