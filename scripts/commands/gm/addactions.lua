-----------------------------------
-- func: addactions [job name, abbreviation, or id]
-- desc: Grants the caller's job actions without completing job quests.
-----------------------------------

---@type BahamutGmCommand
local commandObject = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local fail = bahamut.gmCommands.usageReporter('addactions', '[job name, abbreviation, or id]')

-- Quest group keys are camelCase job display names.
local function groupKey(row)
    return (string.lower(row[2]):gsub('%s', ''))
end

function commandObject.onTrigger(player, value)
    local selectedJob
    if value ~= nil and value ~= '' then
        local _, jobId, row = bahamut.gmCommands.resolveClassJob(value)
        if jobId == nil or jobId == 0 then
            fail(player, string.format('Unknown job "%s". A job is required, not a base class.', value))
            return
        end

        selectedJob = groupKey(row)
    end

    local commands = {}
    for name, questIds in pairs(bahamut.quest.job) do
        if selectedJob == nil or string.lower(name) == selectedJob then
            for _, questId in pairs(questIds) do
                local quest = Quest.getByQuestId(questId)
                if quest ~= nil then
                    for _, reward in pairs(quest.rewards or {}) do
                        for _, commandId in ipairs(reward.commands or {}) do
                            commands[commandId] = string.lower(name)
                        end
                    end
                end
            end
        end
    end

    -- A job action can only sit on the bar while its job is active. Known
    -- actions are requested again so a rerun fills slots freed since a full bar
    -- refused them; the game answers "already set" for ones that are placed.
    local activeJob = bahamut.jobName[player:getJob()]
    local activeKey = activeJob ~= nil and groupKey(activeJob) or nil

    local granted = 0
    local known = 0
    local placed = {}
    for commandId, jobKey in pairs(commands) do
        if player:hasCommand(commandId) then
            known = known + 1
        else
            player:learnCommand(commandId)
            granted = granted + 1
        end

        if jobKey == activeKey then
            placed[#placed + 1] = commandId
        end
    end

    table.sort(placed)
    for _, commandId in ipairs(placed) do
        player:equipAbility(0, commandId)
    end

    local message = string.format('Granted %d job actions; %d already known.', granted, known)
    if #placed > 0 then
        -- The placement runs after this script, so the game reports any action
        -- that does not fit (a full bar) and a rerun retries it.
        message = message .. string.format(
            ' Requested %d hotbar placements; rerun to retry any the game reports as not placed.', #placed)
    end

    bahamut.gmCommands.info(player, 'addactions', message)
end

return commandObject
