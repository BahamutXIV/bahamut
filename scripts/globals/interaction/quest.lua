-----------------------------------
-- Quest
-- Definition lifecycle. Dispatch and declarations live in quest_dispatch.lua.
-----------------------------------

bahamut = bahamut or {}
bahamut.quest = bahamut.quest or {}
bahamut.quest._byQuestId = bahamut.quest._byQuestId or {}
bahamut.director = bahamut.director or {}
bahamut.director._byClassPath = bahamut.director._byClassPath or {}

Quest = Quest or setmetatable({}, { __index = Actor })
function Quest.__eq(q1, q2)
    return q1.questId == q2.questId
end

-- Private storage leaves the public names available to declaration literals.
local sectionListKey = '_sectionList'
local offerListKey = '_offerList'

local registeredListKeys =
{
    sections = sectionListKey,
    offers = offerListKey,
}

-- Lifecycle handlers reset CharVars before running content callbacks.
local onAbandonQuestHandlerKey = '_onAbandonQuestHandler'
local onCompleteQuestHandlerKey = '_onCompleteQuestHandler'

local lifecycleClearHookKeys =
{
    onAbandonQuest = onAbandonQuestHandlerKey,
    onCompleteQuest = onCompleteQuestHandlerKey,
}

function Quest.__index(quest, key)
    local listKey = registeredListKeys[key]
    if listKey ~= nil then
        -- Each miss gets an unshared list that callers may append to.
        return rawget(quest, listKey) or {}
    end

    local handlerKey = lifecycleClearHookKeys[key]
    if handlerKey ~= nil then
        -- settled means a native settlement cleared the CharVars in its own transaction.
        return function(player, activeQuest, settled)
            if settled ~= true then
                quest:clearFlags(player)
            end

            local contentHandler = rawget(quest, handlerKey)
            if contentHandler ~= nil then
                return contentHandler(player, activeQuest)
            end
        end
    end

    return Quest[key]
end

-- Event:actor uses this stable marker for its wire-actor guard.
Quest._isQuestDefinition = true

function Quest:new(questId, directorClassPath)
    local obj = Actor:new(Quest.getVarPrefix(questId))
    setmetatable(obj, self)
    obj.questId = questId
    obj.directorClassPath = directorClassPath
    obj._source = bahamut._currentLoadingFile
    if questId then
        bahamut.quest._byQuestId[questId] = obj
    end

    if directorClassPath then
        bahamut.director._byClassPath[directorClassPath] = obj
    end

    return obj
end

function Quest.getVarPrefix(questId)
    return string.format('Quest[%d]', questId)
end

function Quest.getByQuestId(questId)
    return bahamut.quest._byQuestId[questId]
end

-- Offer requirements come from the promoted retail quest table.
local function disciplineMatches(player, discipline)
    if discipline == 'war_or_magic' then
        return player:isDiscipleOfWar() or player:isDiscipleOfMagic()
    end

    if discipline == 'land' then
        return player:isDiscipleOfLand()
    end

    if discipline == 'hand' then
        return player:isDiscipleOfHand()
    end

    assert(false, 'Quest:meetsLevelRequirement received an unknown discipline ' .. tostring(discipline))
end

local function excludedByActiveClass(eligibility, player)
    if eligibility.excludingClassIds == nil then
        return false
    end

    local activeClassId = player:getClass()
    for _, excludedId in ipairs(eligibility.excludingClassIds) do
        if activeClassId == excludedId then
            return true
        end
    end

    return false
end

-- The opening of every canAcceptQuest: the player neither holds nor has
-- completed this quest.
function Quest:isUntaken(player)
    return not player:hasQuest(self.questId) and not player:hasCompletedQuest(self.questId)
end

-- Missing or unclassified promoted data is an authoring error, not a runtime guess.
function Quest:meetsLevelRequirement(player)
    local req = bahamut.quest._levelReqById[self.questId]
    assert(req ~= nil,
        string.format('Quest:meetsLevelRequirement has no promoted level requirement for quest %s', tostring(self.questId)))
    -- A class quest is offered only while its class is active.
    if req.classId ~= nil and player:getClass() ~= req.classId then
        return false
    end

    local eligibility = req.eligibility
    if eligibility.type == 'all' then
        return player:getClassLevel() >= req.level
    end

    if eligibility.type == 'class' then
        -- The row promotes the trailing class threshold, so both classes can be gated.
        if eligibility.secondaryLevel ~= nil then
            return player:getClass() == eligibility.classId and
                player:getClassLevel() >= req.level and
                player:getClassLevel(eligibility.secondaryClassId) >= eligibility.secondaryLevel
        end

        -- An unknown trailing-class threshold fails closed.
        -- xivl-client-data:docs/quest-gating-findings.md
        assert(false, string.format(
            'Quest:meetsLevelRequirement cannot gate quest %s: the named-class eligibility '
            .. 'has an unknown trailing-class requirement (see data/quests.yaml '
            .. 'eligibility.raw_text)',
            tostring(self.questId)))
    end

    if eligibility.type == 'discipline' then
        if not disciplineMatches(player, eligibility.discipline) then
            return false
        end

        if excludedByActiveClass(eligibility, player) then
            return false
        end

        return player:getClassLevel() >= req.level
    end

    assert(false, string.format(
        'Quest:meetsLevelRequirement cannot gate quest %s: the promoted eligibility is '
        .. 'unclassified (see data/quests.yaml eligibility.raw_text)',
        tostring(self.questId)))
end

function Quest:getProg(player)
    return self:getCharVar(player, 'Prog')
end

function Quest:setProg(player, value, expiry)
    return self:setCharVar(player, 'Prog', value, expiry)
end

local function validateFlagBit(bit, context)
    assert(type(bit) == 'number' and bit % 1 == 0 and
        bit >= 0 and bit <= 31,
        context .. ' requires a flag bit from 0 through 31')
    return bit
end

-- Declarations are checked once per table so a flag read stays a plain index.
local checkedFlagTables = setmetatable({}, { __mode = 'k' })

local function validateFlagDeclaration(flags)
    if checkedFlagTables[flags] then
        return
    end

    local declaredBits = {}
    for name, bit in pairs(flags) do
        -- Legacy uppercase names remain valid until their quests are converted.
        assert(type(name) == 'string' and
            (name:match('^[A-Z][A-Z0-9_]*$') ~= nil or
                name:match('^[A-Z][A-Za-z0-9]*$') ~= nil),
            'quest.flags names must be PascalCase or legacy uppercase identifiers')
        -- Reserved names share this CharVar prefix and would alias storage.
        assert(name ~= 'Prog' and name:match('^Counter[0-3]$') == nil and
            name:match('^Milestone') == nil,
            'quest.flags may not reuse the reserved var name ' .. name)
        validateFlagBit(bit, 'quest.flags.' .. name)
        assert(declaredBits[bit] == nil,
            string.format('quest.flags duplicates bit %d for %s and %s',
                bit, declaredBits[bit] or '', name))
        declaredBits[bit] = name
    end

    checkedFlagTables[flags] = true
end

-- Legacy bit arguments resolve through the same named CharVar declaration.
local function resolveFlagName(quest, flag, context)
    assert(type(quest.flags) == 'table', context .. ' requires quest.flags')
    validateFlagDeclaration(quest.flags)

    if type(flag) == 'string' then
        assert(flag ~= '', context .. ' requires a flag name')
        assert(quest.flags[flag] ~= nil, context .. ' received unknown flag ' .. flag)
        return flag
    end

    local bit = validateFlagBit(flag, context)
    for name, declaredBit in pairs(quest.flags) do
        if declaredBit == bit then
            return name
        end
    end

    assert(false, context .. ' received unknown flag bit ' .. tostring(bit))
end

-- Operations accept either the acting player or its owned quest handle.
local function resolveOwnedQuest(quest, subject, context)
    if subject ~= nil and subject.getQuestFlag ~= nil then
        return subject
    end

    if subject ~= nil and subject.getQuest ~= nil then
        local activeQuest = subject:getQuest(quest.questId)
        -- Dispatch sections are reachable only for owned quests.
        assert(activeQuest ~= nil, string.format(
            '%s requires the player to own quest %s',
            context, tostring(quest.questId)))
        return activeQuest
    end

    assert(false, context .. ' requires an owned quest or the acting player')
end

-- Older fixture handles expose row bits instead of the named CharVar surface.
local function legacyBitHandle(activeQuest)
    return type(activeQuest.getCharVar) ~= 'function' and
        type(activeQuest.getQuestFlag) == 'function'
end

function Quest:getFlag(subject, flag)
    local name = resolveFlagName(self, flag, 'Quest:getFlag')
    local activeQuest = resolveOwnedQuest(self, subject, 'Quest:getFlag')
    if legacyBitHandle(activeQuest) then
        return activeQuest:getQuestFlag(self.flags[name])
    end

    return activeQuest:getCharVar(self.varPrefix .. name) == 1
end

function Quest:setFlag(subject, flag, value)
    assert(type(value) == 'boolean',
        'Quest:setFlag requires a boolean value')
    local activeQuest = resolveOwnedQuest(self, subject, 'Quest:setFlag')
    local name = resolveFlagName(self, flag, 'Quest:setFlag')
    if self:getFlag(activeQuest, name) == value then
        return false
    end

    if legacyBitHandle(activeQuest) then
        activeQuest:setQuestFlag(self.flags[name], value)
        return true
    end

    activeQuest:setCharVar(self.varPrefix .. name, value and 1 or 0)
    return true
end

-- Narrow fixtures can reset declared flags and the four fixed counter slots.
local counterVarNames = { 'Counter0', 'Counter1', 'Counter2', 'Counter3' }

local function forEachClearedVarName(quest, fn)
    if type(quest.flags) == 'table' then
        for name in pairs(quest.flags) do
            fn(name)
        end
    end

    for _, name in ipairs(counterVarNames) do
        fn(name)
    end
end

-- Full lifecycle reset also clears progress and reward milestones.
local function forEachLifecycleClearedVarName(quest, fn)
    forEachClearedVarName(quest, fn)
    fn('Prog')
    local rewards = rawget(quest, 'rewards')
    if type(rewards) == 'table' then
        for milestone in pairs(rewards) do
            fn('Milestone:' .. milestone)
        end
    end
end

function Quest:clearQuestData(subject)
    local activeQuest = resolveOwnedQuest(self, subject, 'Quest:clearQuestData')
    local result = activeQuest:clearQuestData()
    -- Native handles are already clear. The loop supports fixtures with rows only.
    if type(activeQuest.setCharVar) == 'function' then
        forEachLifecycleClearedVarName(self, function(name)
            if activeQuest:getCharVar(self.varPrefix .. name) ~= 0 then
                activeQuest:setCharVar(self.varPrefix .. name, 0)
            end
        end)
    end

    return result
end

-- Lifecycle callbacks run after handle removal, so reset through the player.
function Quest:clearFlags(player)
    -- Fixtures without CharVars cannot observe lifecycle reset.
    if player == nil or type(player.setCharVar) ~= 'function' then
        return
    end

    if type(player.clearVarsWithPrefix) == 'function' then
        -- Prefix reset includes flags, counters, progress, and reward milestones.
        player:clearVarsWithPrefix(self.varPrefix)
        return
    end

    forEachClearedVarName(self, function(name)
        if self:getCharVar(player, name) ~= 0 then
            self:setCharVar(player, name, 0)
        end
    end)
end

function Quest:updateENpcs(subject)
    local activeQuest = resolveOwnedQuest(self, subject, 'Quest:updateENpcs')
    return activeQuest:updateENpcs()
end
