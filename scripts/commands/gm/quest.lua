-----------------------------------
-- func: quest <quest> | add <quest> | complete <quest> | remove <quest> | reset <quest | all> [phase] | reset msq [city] | get <quest> <field> [player] | set <quest> <field> <value> [player]
-- desc: Reports, grants, completes, removes or resets the caller's quests, and reads or edits the variables of the caller's or a named player's. A quest is an id or a name.
-----------------------------------

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local msq              = bahamut.quest.mainScenario

local fail             = bahamut.gmCommands.usageReporter('quest',
    '<quest> | add <quest> | complete <quest> | remove <quest> | reset <quest | all> [phase] | reset msq [city] | get <quest> <field> [player] | set <quest> <field> <value> [player]')
local failAdd          = bahamut.gmCommands.usageReporter('quest add', '<quest name or id>')
local failComplete     = bahamut.gmCommands.usageReporter('quest complete', '<quest name or id>')
local failRemove       = bahamut.gmCommands.usageReporter('quest remove', '<quest name or id>')
local failReset        = bahamut.gmCommands.usageReporter('quest reset', '<quest name or id | all> [phase]')
local failResetMsq     = bahamut.gmCommands.usageReporter('quest reset msq', '[gridania | limsa | uldah]')
local failGet          = bahamut.gmCommands.usageReporter('quest get',
    '<quest> <field: phase|flag0-flag31|counter0-counter3> [player]')
local failSet          = bahamut.gmCommands.usageReporter('quest set',
    '<quest> <field: flag0-flag31|counter0-counter3> <value> [player]')

local function unknownQuest(questArg)
    return string.format('Unknown quest "%s".', tostring(questArg))
end

local function missingQuest(questArg)
    return questArg == nil and 'A quest name or id is required.' or unknownQuest(questArg)
end

local function tokenize(text)
    local tokens = {}
    for token in string.gmatch(text or '', '%S+') do
        tokens[#tokens + 1] = token
    end

    return tokens
end

-----------------------------------
-- status
-----------------------------------

local function status(player, questArg)
    local _, questId = bahamut.gmCommands.resolveQuest(questArg)
    if questId == nil then
        fail(player, missingQuest(questArg))
        return
    end

    local state = 'available'
    local quest = player:getQuest(questId)
    if quest ~= nil then
        state = 'active'
    elseif player:hasCompletedQuest(questId) then
        state = 'completed'
    end

    bahamut.gmCommands.info(player, 'quest',
        string.format('Quest %s is %s.', bahamut.gmCommands.questLabel(questId), state))
end

-----------------------------------
-- add, complete, remove
-----------------------------------

local function add(player, questArg)
    local actor, questId = bahamut.gmCommands.resolveQuest(questArg)
    if actor == nil then
        failAdd(player, missingQuest(questArg))
        return
    end

    if player:addQuest(actor) == false then
        bahamut.gmCommands.error(player, 'quest add', 'The quest journal is full.')
        return
    end

    bahamut.gmCommands.info(player, 'quest add',
        string.format('Added quest %s.', bahamut.gmCommands.questLabel(questId)))
end

local function complete(player, questArg)
    local actor, questId = bahamut.gmCommands.resolveQuest(questArg)
    if actor == nil then
        failComplete(player, missingQuest(questArg))
        return
    end

    -- completeQuest skips a quest that is not in the journal.
    if player:getQuest(questId) == nil then
        bahamut.gmCommands.error(player, 'quest complete', string.format(
            'Quest %s is not in the journal. Use !quest add first.', bahamut.gmCommands.questLabel(questId)))
        return
    end

    player:completeQuest(actor)
    bahamut.gmCommands.info(player, 'quest complete',
        string.format('Completed quest %s.', bahamut.gmCommands.questLabel(questId)))
end

local function remove(player, questArg)
    local actor, questId = bahamut.gmCommands.resolveQuest(questArg)
    if actor == nil then
        failRemove(player, missingQuest(questArg))
        return
    end

    -- abandonQuest skips a quest that is not in the journal.
    if player:getQuest(questId) == nil then
        bahamut.gmCommands.error(player, 'quest remove', string.format(
            'Quest %s is not in the journal.', bahamut.gmCommands.questLabel(questId)))
        return
    end

    player:abandonQuest(actor)
    bahamut.gmCommands.info(player, 'quest remove',
        string.format('Removed quest %s.', bahamut.gmCommands.questLabel(questId)))
end

-----------------------------------
-- reset
-----------------------------------

local cities       =
{
    limsa =
    {
        town = bahamut.initialTown.LIMSA_LOMINSA,
        quests = { msq.SHAPELESS_MELODY, msq.TREASURES_OF_THE_MAIN, msq.LEGENDS_ADRIFT, msq.NEVER_THE_TWAIN_SHALL_MEET },
    },
    gridania =
    {
        town = bahamut.initialTown.GRIDANIA,
        quests = { msq.SUNDERED_SKIES, msq.SOULS_GONE_WILD, msq.WHISPERS_IN_THE_WOOD, msq.BECKON_OF_THE_ELEMENTALS },
    },
    uldah =
    {
        town = bahamut.initialTown.ULDAH,
        quests = { msq.FLOWERS_FOR_ALL, msq.COURT_IN_THE_SANDS, msq.GOLDEN_SACRIFICES, msq.CALAMITY_COMETH },
    },
}

-- Every city's chain continues into these.
local sharedQuests =
{
    msq.FADE_TO_WHITE,
    msq.TOGETHER_WE_STAND,
    msq.TOLL_OF_THE_WARDEN,
    msq.FOREVER_TAKEN,
    msq.LORD_ERRANT,
    msq.OF_MEN_THEY_SING,
    msq.FUTURES_PERFECT,
}

local function cityForTown(town)
    for name, city in pairs(cities) do
        if city.town == town then
            return name, city
        end
    end
end

local function resetAll(player)
    local ids = bahamut.gmCommands.heldQuestIds(player)
    for _, questId in ipairs(ids) do
        bahamut.gmCommands.resetQuest(player, questId)
    end

    bahamut.gmCommands.info(player, 'quest reset', string.format('Reset %d quests.', #ids))
end

local function resetMsq(player, cityArg)
    local cityName, city
    if cityArg == nil then
        cityName, city = cityForTown(player:getInitialTown())
        if city == nil then
            failResetMsq(player, 'The caller has no starting city; name one.')
            return
        end
    else
        cityName = string.lower(cityArg):gsub('[^a-z]', '')
        if cityName == 'limsalominsa' then
            cityName = 'limsa'
        end

        city = cities[cityName]
        if city == nil then
            failResetMsq(player, string.format('Unknown city "%s".', cityArg))
            return
        end
    end

    if player:getContentGroupId() ~= 0 then
        bahamut.gmCommands.error(player, 'quest reset', 'Leave the duty first.')
        return
    end

    local profile = bahamut.starterProfile.towns[city.town]
    local cleared = 0
    for _, list in ipairs({ city.quests, sharedQuests }) do
        for _, questId in ipairs(list) do
            if bahamut.gmCommands.resetQuest(player, questId) ~= nil then
                cleared = cleared + 1
            end
        end
    end

    -- The login hook replays the opening for an opener at phase 0 in its zone.
    if player:addQuest(profile.questId, true) == false then
        bahamut.gmCommands.error(player, 'quest reset', string.format(
            'Cleared %d %s main scenario quests, but the quest journal is full. Abandon a quest and run it again.',
            cleared, cityName))
        return
    end

    local pos = profile.position
    getWorldManager():changeZone(player, nil, 0, bahamut.spawn.ANIM1,
        pos.x, pos.y, pos.z, pos.rotation, profile.zoneId)

    bahamut.gmCommands.info(player, 'quest reset', string.format(
        'Cleared %d %s main scenario quests and requested quest %d again. Log out and back in to replay the opening.',
        cleared, cityName, profile.questId))
end

-- A trailing number is the phase; the rest names the quest.
local function splitPhase(text)
    local name, phaseText = string.match(text, '^(.-)%s+(%S+)$')
    if name ~= nil and name ~= '' and tonumber(phaseText) ~= nil then
        return name, phaseText
    end

    return text, nil
end

local function reset(player, argument)
    if argument == '' then
        failReset(player, 'A quest name or id, or all, is required.')
        return
    end

    local tokens = tokenize(argument)
    if string.lower(tokens[1]) == 'msq' then
        local cityArg = table.concat(tokens, ' ', 2)
        resetMsq(player, cityArg ~= '' and cityArg or nil)
        return
    end

    local questArg, phaseArg = splitPhase(argument)
    local phase
    if phaseArg ~= nil then
        phase = tonumber(phaseArg)
        if phase < 0 or phase > 65535 or phase % 1 ~= 0 then
            failReset(player, 'Phase must be a whole number from 0 to 65535' .. bahamut.gmCommands.got(phaseArg) .. '.')
            return
        end
    end

    if string.lower(questArg) == 'all' then
        if phase ~= nil then
            failReset(player, 'all does not take a phase.')
            return
        end

        resetAll(player)
        return
    end

    local _, questId = bahamut.gmCommands.resolveQuest(questArg)
    if questId == nil then
        failReset(player, unknownQuest(questArg))
        return
    end

    local label = bahamut.gmCommands.questLabel(questId)
    if phase == nil then
        local was = bahamut.gmCommands.resetQuest(player, questId)
        bahamut.gmCommands.info(player, 'quest reset', string.format(
            'Reset quest %s (was %s).', label, was or 'not held'))
        return
    end

    local was, refusal = bahamut.gmCommands.resetQuestToPhase(player, questId, phase)
    if refusal ~= nil then
        bahamut.gmCommands.error(player, 'quest reset', refusal)
        return
    end

    local summary = string.format('Reset quest %s (was %s) and requested it at phase %d.',
        label, was or 'not held', phase)
    bahamut.gmCommands.info(player, 'quest reset', summary)
end

-----------------------------------
-- get, set
-----------------------------------

-- Returns kind and index, or nil for an unreadable field name.
local function parseField(text, allowPhase)
    text = string.lower(text)
    if allowPhase and text == 'phase' then
        return 'phase', 0
    end

    local flag = string.match(text, '^flag(%d+)$')
    if flag ~= nil and tonumber(flag) <= 31 then
        return 'flag', tonumber(flag)
    end

    local counter = string.match(text, '^counter(%d+)$')
    if counter ~= nil and tonumber(counter) <= 3 then
        return 'counter', tonumber(counter)
    end

    return nil
end

-- Flag n is bit n of the held flags.
local function flagBit(flags, index)
    return math.floor(flags / 2 ^ index) % 2
end

-- A held quest's value for the field, or nil when the target does not hold it.
-- The caller's own quest goes through the live handle; another player through
-- getQuestState, whose counters are an array from counter0.
local function readField(player, target, questId, kind, index)
    if target.actorId == player.actorId then
        local quest = target:getQuest(questId)
        if quest == nil then
            return nil
        end

        if kind == 'phase' then
            return quest:getPhase()
        elseif kind == 'flag' then
            return quest:getQuestFlag(index) and 1 or 0
        end

        return quest:getCounter(index)
    end

    local state = target:getQuestState(questId)
    if state == nil then
        return nil
    end

    if kind == 'phase' then
        return state.phase
    elseif kind == 'flag' then
        return flagBit(state.flags, index)
    end

    return state.counters[index + 1]
end

local function get(player, argument)
    local questArg, fieldText, targetName = string.match(argument, '^%s*(%S+)%s+(%S+)%s*(.-)%s*$')
    if questArg == nil then
        failGet(player, 'A quest and a field are required.')
        return
    end

    local _, questId = bahamut.gmCommands.resolveQuest(questArg)
    if questId == nil then
        failGet(player, string.format('Unknown quest "%s".', questArg))
        return
    end

    local kind, index = parseField(fieldText, true)
    if kind == nil then
        failGet(player, 'Field must be phase, flag0 to flag31, or counter0 to counter3'
            .. bahamut.gmCommands.got(fieldText) .. '.')
        return
    end

    local target, refusal = bahamut.gmCommands.resolveLocalPlayer(player, targetName ~= '' and targetName or nil)
    if target == nil then
        bahamut.gmCommands.error(player, 'quest get', refusal)
        return
    end

    local label = bahamut.gmCommands.questLabel(questId)
    local value = readField(player, target, questId, kind, index)
    if value == nil then
        bahamut.gmCommands.error(player, 'quest get',
            string.format('%s does not hold quest %s.', target:getName(), label))
        return
    end

    bahamut.gmCommands.info(player, 'quest get',
        string.format("%s's quest %s %s: %d", target:getName(), label, string.lower(fieldText), value))
end

local function set(player, argument)
    local questArg, fieldText, valueText, targetName =
        string.match(argument, '^%s*(%S+)%s+(%S+)%s+(%S+)%s*(.-)%s*$')
    if questArg == nil then
        failSet(player, 'A quest, a field and a value are required.')
        return
    end

    local _, questId = bahamut.gmCommands.resolveQuest(questArg)
    if questId == nil then
        failSet(player, string.format('Unknown quest "%s".', questArg))
        return
    end

    if string.lower(fieldText) == 'phase' then
        bahamut.gmCommands.error(player, 'quest set',
            'Quest progress does not change through this command; use !quest reset <quest> <phase>.')
        return
    end

    local kind, index = parseField(fieldText, false)
    if kind == nil then
        failSet(player, 'Field must be flag0 to flag31 or counter0 to counter3'
            .. bahamut.gmCommands.got(fieldText) .. '.')
        return
    end

    local value = string.match(valueText, '^%d+$') and tonumber(valueText) or nil
    local maxValue = kind == 'flag' and 1 or 65535
    if value == nil or value > maxValue then
        failSet(player, string.format('A %s value must be a whole number from 0 to %d%s.',
            kind, maxValue, bahamut.gmCommands.got(valueText)))
        return
    end

    local target, refusal = bahamut.gmCommands.resolveLocalPlayer(player, targetName ~= '' and targetName or nil)
    if target == nil then
        bahamut.gmCommands.error(player, 'quest set', refusal)
        return
    end

    local label = bahamut.gmCommands.questLabel(questId)
    local own = target.actorId == player.actorId
    local held
    if own then
        held = target:getQuest(questId)
    else
        held = target:getQuestState(questId)
    end

    if held == nil then
        bahamut.gmCommands.error(player, 'quest set',
            string.format('%s does not hold quest %s.', target:getName(), label))
        return
    end

    if own and kind == 'flag' then
        held:setQuestFlag(index, value == 1)
    elseif own then
        held:setCounter(index, value)
    elseif kind == 'flag' then
        target:setQuestFlag(questId, index, value == 1)
    else
        target:setQuestCounter(questId, index, value)
    end

    bahamut.gmCommands.info(player, 'quest set',
        string.format('Requested quest %s %s = %d for %s.', label, string.lower(fieldText), value, target:getName()))
end

-----------------------------------
-- dispatch
-----------------------------------

-- Verbs whose quest is the rest of the line take it whole, so a name may hold spaces.
local function wholeName(handler)
    return function(player, argument)
        handler(player, argument ~= '' and argument or nil)
    end
end

local verbs =
{
    add      = wholeName(add),
    complete = wholeName(complete),
    remove   = wholeName(remove),
    reset    = reset,
    get      = get,
    set      = set,
}

function commandObject.onTrigger(player, argument)
    local verb, rest = string.match(argument or '', '^%s*(%S+)%s*(.-)%s*$')
    if verb == nil then
        fail(player, 'A quest name or id, or a verb, is required.')
        return
    end

    local handler = verbs[string.lower(verb)]
    if handler ~= nil then
        handler(player, rest)
        return
    end

    status(player, string.match(argument, '^%s*(.-)%s*$'))
end

return commandObject
