-----------------------------------
-- func: guildleve list [regional|local] | status | accept <id> | start <id> [difficulty] | reset <id>
-- desc: Lists the loaded guildleve ids by category, reports the caller's active regional guildleve,
--       or accepts, starts or resets a regional one without an aetheryte camp.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 1,
    parameters = 's',
}

local fail             = bahamut.gmCommands.usageReporter('guildleve',
    'list [regional|local] | status | accept <id> | start <id> [difficulty] | reset <id>')
-- The GM level each verb that changes state needs; the file's permission is the lowest of all.
local verbLevels       = { accept = 3, start = 3, reset = 4 }

local idsPerLine       = 16
local categories       = { 'regional', 'local' }

local function listCategory(player, category)
    local ids = {}
    for guildleveId, guildleve in pairs(bahamut.guildleve._byId) do
        if guildleve.category == category then
            ids[#ids + 1] = guildleveId
        end
    end

    table.sort(ids)
    if #ids == 0 then
        bahamut.gmCommands.info(player, 'guildleve', string.format('No %s guildleves are loaded.', category))
        return
    end

    bahamut.gmCommands.info(player, 'guildleve', string.format('%d %s guildleves:', #ids, category))
    for first = 1, #ids, idsPerLine do
        bahamut.gmCommands.info(player, 'guildleve',
            table.concat(ids, ', ', first, math.min(first + idsPerLine - 1, #ids)))
    end
end

local function reportStatus(player)
    local director = player:getGuildleveDirector()
    if director == nil then
        bahamut.gmCommands.info(player, 'guildleve', 'No regional guildleve is active.')
        return
    end

    local state = 'in progress'
    if director.isCompleted then
        state = 'completed'
    elseif director.isFailed then
        state = 'failed'
    end

    bahamut.gmCommands.info(player, 'guildleve', string.format(
        'Guildleve %d: %s, difficulty index %d, attempt %d, aims %scomplete.',
        director.guildleveId, state, director.selectedDifficulty, director.attemptCount,
        director.aimsComplete and '' or 'not '))
end

local function regionalDefinition(id)
    local definition = bahamut.guildleve.getById(id)
    return definition ~= nil and definition.category == 'regional' and definition or nil
end

local function refuse(player, message)
    bahamut.gmCommands.error(player, 'guildleve', message)
end

-- The id must be loaded and regional; local guildleves have no GM verbs.
local function checkRegional(player, id)
    if regionalDefinition(id) ~= nil then
        return true
    end

    refuse(player, string.format('%d is not a loaded regional Guildleve.', id))
    return false
end

local function startGuildleve(player, id, difficulty)
    local definition = regionalDefinition(id)
    local data = getGuildleveData(id)
    if definition.contentScript == nil or data == nil then
        refuse(player, string.format('Guildleve %d is not yet available.', id))
        return
    end

    if data.heldBack == true then
        refuse(player, string.format('Guildleve %d is held back and cannot be started.', id))
        return
    end

    -- A private area is not the public zone the run starts in.
    if player:getPrivateArea() ~= nil then
        refuse(player, 'Leave the private area before starting a Guildleve.')
        return
    end

    -- Native creation refuses any other zone, which would fail the whole batch.
    local zoneId = player:getZoneId()
    if data.markerZoneId ~= 0 and data.markerZoneId ~= zoneId then
        refuse(player, string.format('Guildleve %d starts in zone %d; you are in zone %d.',
            id, data.markerZoneId, zoneId))
        return
    end

    if player:getGuildleveDirector() ~= nil then
        refuse(player, 'A Guildleve is already running here.')
        return
    end

    -- Starting replaces the content group, which would drop the caller from a running Behest.
    if player:getContentGroupId() ~= 0 then
        refuse(player, 'Leave the current content before starting a Guildleve.')
        return
    end

    bahamut.guildleve.startAccepted(player, id, difficulty)
    bahamut.gmCommands.info(player, 'guildleve', string.format(
        'Requested Guildleve %d start at difficulty %d.', id, difficulty))
end

-- Abandons the running attempt the way the aetheryte menu's abandon choice does, then restores
-- the allowance that attempt spent.
local function resetGuildleve(player, id)
    local director = player:getGuildleveDirector()
    if director == nil or director.guildleveId ~= id or director.isPartyParticipant == true or
        director.startTime == 0 or director.isCompleted or director.isFailed then
        refuse(player, string.format('Guildleve %d has no running attempt here; nothing changed.', id))
        if director == nil then
            bahamut.gmCommands.info(player, 'guildleve', 'An accepted attempt that is not started cannot be abandoned; start it first.')
        end

        return
    end

    -- Abandoning fails each participant's own paid attempt, and only the caller's is restored.
    if director.partyParticipantCount > 0 then
        refuse(player, string.format('Guildleve %d has party participants (%d); nothing changed.', id, director.partyParticipantCount))
        return
    end

    director:abandonGuildleve()
    player:getZone():contentFinished()
    director:endDirector()
    getWorldManager():gmRestoreGuildleveAllowance(id)
end

-- Handles accept, start and reset: "<id>" and, for start, an optional difficulty.
local function runStateVerb(player, verb, rest)
    local idText, difficultyText = string.match(rest, '^(%S*)%s*(.-)$')
    local id = tonumber(idText)
    if id == nil or id < 1 or id % 1 ~= 0 then
        fail(player, string.format('"%s" needs a positive Guildleve id%s.', verb, bahamut.gmCommands.got(idText ~= '' and idText or nil)))
        return
    end

    local difficulty = 1
    if verb == 'start' and difficultyText ~= '' then
        difficulty = tonumber(difficultyText)
        if difficulty == nil or difficulty < 1 or difficulty > 5 or difficulty % 1 ~= 0 then
            fail(player, 'The difficulty must be 1 to 5' .. bahamut.gmCommands.got(difficultyText) .. '.')
            return
        end
    elseif verb ~= 'start' and difficultyText ~= '' then
        fail(player, string.format('"%s" takes only an id.', verb))
        return
    end

    if not bahamut.gmCommands.requireGmLevel(player, 'guildleve', verb, verbLevels[verb]) or
        not checkRegional(player, id) then
        return
    end

    if verb == 'accept' then
        getWorldManager():gmAcceptGuildleve(id)
    elseif verb == 'start' then
        startGuildleve(player, id, difficulty)
    else
        resetGuildleve(player, id)
    end
end

function commandObject.onTrigger(player, argument)
    local verb, rest = string.match(argument or '', '^%s*(%S+)%s*(.-)%s*$')
    if verb == nil then
        fail(player, 'A guildleve verb is required.')
        return
    end

    verb = string.lower(verb)
    rest = string.lower(rest)
    if verb == 'status' then
        if rest ~= '' then
            fail(player, '"status" takes no argument.')
            return
        end

        reportStatus(player)
        return
    end

    if verbLevels[verb] ~= nil then
        runStateVerb(player, verb, rest)
        return
    end

    if verb ~= 'list' then
        fail(player, string.format('Unknown guildleve verb "%s".', verb))
        return
    end

    if rest ~= '' and rest ~= 'regional' and rest ~= 'local' then
        fail(player, 'The list category must be regional or local' .. bahamut.gmCommands.got(rest) .. '.')
        return
    end

    for _, category in ipairs(categories) do
        if rest == '' or rest == category then
            listCategory(player, category)
        end
    end
end

return commandObject
