-----------------------------------
-- Quest Dispatch
-- NPC section/offer registration, active-route resolution, event/completion
-- routing, and quest.sections/offers/phases/... declaration-literal
-- consumption. The Quest class itself lives in quest.lua, and
-- Quest:transition lives in quest_transition.lua.
-----------------------------------

bahamut = bahamut or {}
bahamut.quest = bahamut.quest or {}
bahamut.director = bahamut.director or {}
bahamut.questDispatch = bahamut.questDispatch or {}
bahamut.questDispatch._sections = bahamut.questDispatch._sections or {}
bahamut.questDispatch._offers = bahamut.questDispatch._offers or {}
bahamut.questDispatch._engineHookQuests = bahamut.questDispatch._engineHookQuests or {}
bahamut.questDispatch._topics = bahamut.questDispatch._topics or {}

-- Same private storage keys as quest.lua's Quest.__index/__eq: this file owns
-- the __newindex side of the declaration contract (registration and literal
-- consumption), quest.lua owns the read side.
local sectionListKey = '_sectionList'
local sectionsDeclaredKey = '_sectionsDeclared'
local offerListKey = '_offerList'
local offersDeclaredKey = '_offersDeclared'
local npcAliasesKey = '_npcAliases'
local onAbandonQuestHandlerKey = '_onAbandonQuestHandler'
local onCompleteQuestHandlerKey = '_onCompleteQuestHandler'
---@enum bahamut.questPriority
bahamut.questPriority = bahamut.questPriority or
    {
        FALLBACK = 1,
        DEFAULT = 10,
        OFFER = 20,
        ACTIVE = 50,
    }

local questPriorityValues =
{
    [bahamut.questPriority.FALLBACK] = true,
    [bahamut.questPriority.DEFAULT] = true,
    [bahamut.questPriority.OFFER] = true,
    [bahamut.questPriority.ACTIVE] = true,
}

local function foldNpcName(npcName)
    assert(type(npcName) == 'string' and npcName ~= '',
        'quest dispatch NPC name must be a non-empty string')
    return bahamut.npc.foldActorName(npcName)
end

local function zoneBucket(registry, zoneId, npcName)
    local byNpc = registry[zoneId]
    if not byNpc then
        byNpc = {}
        registry[zoneId] = byNpc
    end

    local foldedName = foldNpcName(npcName)
    local bucket = byNpc[foldedName]
    if not bucket then
        bucket = {}
        byNpc[foldedName] = bucket
    end

    return bucket, foldedName
end

local function appendEntry(
    registry, quest, spec, zoneId, npcName, npcSpec, kind, zoneSpec, options)
    assert(type(zoneId) == 'number',
        'quest dispatch registration requires a numeric zone id')
    assert(type(spec) == 'table', 'quest dispatch registration requires a spec table')
    assert(type(npcSpec) == 'table', 'quest dispatch NPC spec must be a table')

    local priority = spec.priority
    if priority == nil and options ~= nil then
        priority = options.defaultPriority
    end

    if priority == nil then
        priority = bahamut.questPriority.DEFAULT
    end

    assert(questPriorityValues[priority] == true,
        'quest dispatch priority must be a bahamut.questPriority value')

    local bucket = zoneBucket(registry, zoneId, npcName)

    bucket[#bucket + 1] =
    {
        quest = quest,
        section = kind == 'section' and spec or nil,
        offer = kind == 'offer' and spec or nil,
        npc = npcSpec,
        zone = zoneSpec,
        checkArgs = options ~= nil and options.checkArgs or nil,
        priority = priority,
        _source = bahamut._currentLoadingFile,
    }
end

local function clearRegistrySource(registry, sourcePath)
    local removed = 0
    for zoneId, byNpc in pairs(registry) do
        for foldedName, bucket in pairs(byNpc) do
            local kept = {}
            for _, entry in ipairs(bucket) do
                if entry._source == sourcePath then
                    removed = removed + 1
                else
                    kept[#kept + 1] = entry
                end
            end

            if #kept == 0 then
                byNpc[foldedName] = nil
            else
                byNpc[foldedName] = kept
            end
        end

        local hasEntries = false
        for _ in pairs(byNpc) do
            hasEntries = true
            break
        end

        if not hasEntries then
            registry[zoneId] = nil
        end
    end

    return removed
end

function bahamut.questDispatch.registerSection(
    quest, sectionSpec, zoneId, npcName, npcSpec, zoneSpec, options)
    appendEntry(
        bahamut.questDispatch._sections,
        quest,
        sectionSpec,
        zoneId,
        npcName,
        npcSpec,
        'section',
        zoneSpec,
        options)
end

function bahamut.questDispatch.registerOffer(quest, offerSpec, zoneId, npcName, npcSpec)
    appendEntry(
        bahamut.questDispatch._offers,
        quest,
        offerSpec,
        zoneId,
        npcName,
        npcSpec,
        'offer')
end

-- A talk topic is a conversation an NPC class offers without a held quest,
-- listed beside the held quest's own route on the client's topic list. spec:
-- { actorClassId, staticActor, check(player, npc) -> boolean, onTrigger(player, npc) }.
-- A reload of the declaring file replaces its own entry; any other file
-- declaring the same class and static actor is an error.
function bahamut.questDispatch.registerTopic(spec)
    assert(type(spec) == 'table', 'registerTopic requires a spec table')
    assert(type(spec.actorClassId) == 'number',
        'registerTopic requires a numeric actorClassId')
    assert(type(spec.staticActor) == 'string' and spec.staticActor ~= '',
        'registerTopic requires a static actor name')
    assert(type(spec.check) == 'function', 'registerTopic requires a check function')
    assert(type(spec.onTrigger) == 'function', 'registerTopic requires an onTrigger function')

    local topics = bahamut.questDispatch._topics
    local bucket = topics[spec.actorClassId]
    if bucket == nil then
        bucket = {}
        topics[spec.actorClassId] = bucket
    end

    local source = bahamut._currentLoadingFile
    local entry =
    {
        actorClassId = spec.actorClassId,
        staticActor = spec.staticActor,
        check = spec.check,
        onTrigger = spec.onTrigger,
        _source = source,
    }
    for index, existing in ipairs(bucket) do
        if existing.staticActor == spec.staticActor then
            assert(existing._source == source, string.format(
                'registerTopic: class %d already offers topic %s',
                spec.actorClassId, spec.staticActor))
            bucket[index] = entry
            return
        end
    end

    bucket[#bucket + 1] = entry
end

local function clearTopicSource(sourcePath)
    local removed = 0
    local topics = bahamut.questDispatch._topics
    for classId, bucket in pairs(topics) do
        local kept = {}
        for _, entry in ipairs(bucket) do
            if entry._source == sourcePath then
                removed = removed + 1
            else
                kept[#kept + 1] = entry
            end
        end

        topics[classId] = #kept > 0 and kept or nil
    end

    return removed
end

function bahamut.questDispatch.reset()
    bahamut.questDispatch._sections = {}
    bahamut.questDispatch._offers = {}
    bahamut.questDispatch._engineHookQuests = {}
    bahamut.questDispatch._topics = {}
    bahamut.quest.resetCompletions()
end

function bahamut.questDispatch.clearFromSource(sourcePath)
    return clearRegistrySource(bahamut.questDispatch._sections, sourcePath) +
        clearRegistrySource(bahamut.questDispatch._offers, sourcePath) +
        clearTopicSource(sourcePath)
end

local function concreteZone(player)
    if not player or not player.getZoneId then
        return nil
    end

    return player:getZoneId()
end

-- One store read per lookup, shared by every entry the bucket holds. Keyed by
-- the definition itself because two definitions may share a quest id. A check
-- takes progress as an argument and must never move it.
local function progLookup(cache, quest, player)
    local reader = cache[quest]
    if reader == nil then
        reader = bahamut.quest.progReader(quest, player)
        cache[quest] = reader
    end

    return reader()
end

local function eligibleEntries(registry, player, zoneId, npcName, isSection)
    local byNpc = registry[zoneId]
    local bucket = byNpc and byNpc[foldNpcName(npcName)]
    local matchesByQuest = {}
    local progCache = {}
    for _, entry in ipairs(bucket or {}) do
        local quest = entry.quest
        local matches = false
        local activeQuest
        if isSection then
            if player:hasQuest(quest.questId) then
                activeQuest = player:getQuest(quest.questId)
                local check = entry.section.check
                if check == nil then
                    matches = true
                elseif entry.checkArgs == 'prog' then
                    matches = check(
                        player, progLookup(progCache, quest, player), activeQuest)
                else
                    matches = check(player, activeQuest)
                end
            end
        elseif not player:hasQuest(quest.questId) then
            local check = entry.offer.check or quest.canAcceptQuest
            matches = check == nil or check(player)
        end

        if matches then
            local previous = matchesByQuest[quest.questId]
            if previous == nil or entry.priority > previous.entry.priority then
                matchesByQuest[quest.questId] = { entry = entry, activeQuest = activeQuest }
            end
        end
    end

    local matches = {}
    for _, route in pairs(matchesByQuest) do
        matches[#matches + 1] = route
    end

    table.sort(matches, function(left, right)
        if left.entry.priority ~= right.entry.priority then
            return left.entry.priority > right.entry.priority
        end

        return left.entry.quest.questId < right.entry.quest.questId
    end)
    return matches
end

local function selectedEntry(registry, player, zoneId, npcName, isSection)
    local byNpc = registry[zoneId]
    if not byNpc then
        return nil
    end

    local bucket = byNpc[foldNpcName(npcName)]
    if not bucket then
        return nil
    end

    local progCache = {}
    local selected
    for _, entry in ipairs(bucket) do
        local quest = entry.quest
        local matches = false
        local activeQuest
        if isSection then
            if player:hasQuest(quest.questId) then
                activeQuest = player:getQuest(quest.questId)
                local check = entry.section.check
                if check == nil then
                    matches = true
                elseif entry.checkArgs == 'prog' then
                    matches = check(
                        player, progLookup(progCache, quest, player), activeQuest)
                else
                    matches = check(player, activeQuest)
                end
            end
        elseif not player:hasQuest(quest.questId) then
            local check = entry.offer.check or quest.canAcceptQuest
            matches = check == nil or check(player)
        end

        if matches and selected ~= nil and
            entry.priority == selected.entry.priority and
            not rawequal(entry.quest, selected.entry.quest) then
            -- Same-tier ambiguity is unarbitrable in general, so registration
            -- accepts it unconditionally. It only matters if two quests ever
            -- match at once, which is what this hard-errors on.
            error(string.format(
                'quest dispatch has simultaneous same-tier matches for one NPC (quests %d and %d)',
                selected.entry.quest.questId, entry.quest.questId))
        end

        if matches and (selected == nil or entry.priority > selected.entry.priority) then
            selected = { entry = entry, activeQuest = activeQuest }
        end
    end

    return selected
end

-- Each city ships an 'a'-variant copy of its zone (fst0Town01a and kin in
-- sql/zones.sql) holding the same populace, so a route declares the
-- base city once and serves both. Built lazily: this file loads before the
-- zone enum.
local baseCityZone
local function getBaseCityZone(zoneId)
    if baseCityZone == nil then
        baseCityZone =
        {
            [bahamut.zone.GRIDANIA_206] = bahamut.zone.GRIDANIA,
            [bahamut.zone.LIMSA_LOMINSA_230] = bahamut.zone.LIMSA_LOMINSA,
            [bahamut.zone.ULDAH_209] = bahamut.zone.ULDAH,
        }
    end

    return baseCityZone[zoneId]
end

local function matchingEntries(registry, player, zoneId, npcName, isSection)
    local routes = eligibleEntries(registry, player, zoneId, npcName, isSection)
    local baseZone = getBaseCityZone(zoneId)
    if #routes == 0 and baseZone ~= nil then
        routes = eligibleEntries(registry, player, baseZone, npcName, isSection)
    end

    return routes
end

local function matchingEntry(registry, player, zoneId, npcName, isSection)
    if zoneId == nil or npcName == nil then
        return nil
    end

    local selected = selectedEntry(registry, player, zoneId, npcName, isSection)
    if selected ~= nil then
        return selected
    end

    -- An explicit entry under the variant id always wins. The base city is
    -- only consulted when the variant lookup selects nothing.
    local baseZone = getBaseCityZone(zoneId)
    if baseZone == nil then
        return nil
    end

    return selectedEntry(registry, player, baseZone, npcName, isSection)
end

local function findMatchingSection(player, zoneId, npcName)
    return matchingEntry(bahamut.questDispatch._sections, player, zoneId, npcName, true)
end

local function findMatchingOffer(player, zoneId, npcName)
    return matchingEntry(bahamut.questDispatch._offers, player, zoneId, npcName, false)
end

function bahamut.questDispatch.findActiveRoute(player, npcName)
    return findMatchingSection(player, concreteZone(player), npcName)
end

function bahamut.questDispatch.findOfferRoute(player, npcName)
    return findMatchingOffer(player, concreteZone(player), npcName)
end

local eventHandlerByType =
{
    [2] = 'onPush',
    [3] = 'onEmote',
}

local findQuestHookRoute
local routeTalkCandidates
local characterBucket
local selectedTalkByCharacter = {}

local function eventHandlerKey(player)
    local getType = player.getEventType
    if not getType then return 'onTrigger' end

    return eventHandlerByType[getType(player)] or 'onTrigger'
end

local function currentEventName(player)
    if player.getEventName then return player:getEventName() end

    return nil
end

local function actionOutcome(result)
    if Action and Action.isOutcome and Action.isOutcome(result) then
        return result
    end

    if result == false then
        return Action.makeOutcome(Action.Outcome.Fallback, result)
    end

    return Action.makeOutcome(Action.Outcome.Handled, result)
end

local function executeHandler(
    handler, player, npc, activeQuest, eventName, cause, noActionOnNil, eventResult)
    if handler == nil then
        return nil
    end

    local parseActionDef = bahamut.actionParser and
        bahamut.actionParser.parseActionDef
    local function invoke(value)
        if type(value) == 'table' and type(value.perform) == 'function' then
            return value:perform(player, npc)
        elseif type(value) == 'function' then
            return value(player, npc, activeQuest, eventName, cause, eventResult)
        end

        return value
    end

    local parsed = parseActionDef and parseActionDef(handler) or handler
    local result = invoke(parsed)
    if not Action.isOutcome(result) and parseActionDef then
        local returned = parseActionDef(result)
        if returned ~= nil then
            result = invoke(returned)
        end
    end

    if noActionOnNil and result == nil then
        return Action.makeOutcome(Action.Outcome.NoAction)
    end

    return actionOutcome(result)
end

-- A record must never outlive the invocation that made it, so every exit
-- clears it: a handler that raises would otherwise leave one behind for the
-- next call on that character. A handler that parks resumes inside the
-- protected call and keeps its own record across the park.
local function invokeWithCompletion(player, completion, ...)
    local previous = bahamut.quest.beginCompletion(player, completion)
    local ok, outcome = pcall(executeHandler, ...)
    bahamut.quest.endCompletion(player, previous)
    if not ok then
        error(outcome, 0)
    end

    return outcome
end

local function legacyRouteResult(outcome)
    if outcome == nil then
        return false
    end

    if not Action.isOutcome(outcome) then
        return outcome ~= false
    end

    return outcome.kind ~= Action.Outcome.Fallback and
        outcome.kind ~= Action.Outcome.Error
end

-- A declined scene was handled. Only its explicit decline flag suppresses
-- default talk; a normal Fallback still reports an unmatched route.
local function eventRouteResult(outcome)
    if Action.isOutcome(outcome) and outcome.kind == Action.Outcome.Fallback and
        outcome.eventDeclined == true then
        return true
    end

    return legacyRouteResult(outcome)
end

-- Unwrap sequence progress so the completion cause and event name stay paired.
local function startedOutcome(outcome)
    if not Action.isOutcome(outcome) then
        return nil
    end

    if outcome.eventStarted == true and outcome.eventYielded == true then
        return outcome
    end

    if outcome.kind == Action.Outcome.Progress then
        return startedOutcome(outcome.value)
    end

    return nil
end

local function isResumedEventCoroutine()
    if not coroutine or type(coroutine.running) ~= 'function' then
        return false
    end

    local running, isMain = coroutine.running()
    return running ~= nil and isMain ~= true
end

local function routeSectionCompletion(player, npc, npcName, eventName, cause, selected)
    local talking = selectedTalkByCharacter[characterBucket(player)]
    local section = selected
    if section == nil and talking ~= nil and talking.npcName == npcName and
        (talking.actorId == nil or (npc.getID and npc:getID() == talking.actorId)) then
        section = talking.section
    end

    if section == nil then
        section = findMatchingSection(player, concreteZone(player), npcName)
    end

    if not section then
        return Action.makeOutcome(Action.Outcome.Fallback)
    end

    local npcHooks = section.entry.npc
    local zoneHooks = section.entry.zone
    local sectionHooks = section.entry.section
    local handler = npcHooks and npcHooks.onFinish

    -- The zone table's completion entries are shared by its NPCs, so they sit
    -- between the NPC that ran the event and the section-wide fallback.
    if handler == nil and zoneHooks then
        handler = zoneHooks.onFinish
    end

    if handler == nil and sectionHooks then
        handler = sectionHooks.onFinish
    end

    if handler == nil then
        return Action.makeOutcome(Action.Outcome.NoAction)
    end

    if type(handler) == 'table' then
        local parseActionDef = bahamut.actionParser and
            bahamut.actionParser.parseActionDef
        local action = parseActionDef and parseActionDef(handler)
        handler = action or handler[eventName]
        if handler == nil then
            return Action.makeOutcome(Action.Outcome.NoAction)
        end
    end

    -- The completed event's client result (leading numeric choice, nil when
    -- absent) is threaded into keyed completion handlers as a trailing arg.
    local eventResult = player:getEventResult()
    -- Dispatch records the completion cause for transition actions.
    -- A present completion handler must never emit Fallback: that kind is
    -- reserved for "no active section", and an action definition converts
    -- nil/false results to Fallback before the nil mapping can see them.
    local outcome = invokeWithCompletion(
        player,
        {
            activeQuest = section.activeQuest,
            eventName = eventName,
            cause = cause,
        },
        handler, player, npc, section.activeQuest, eventName, cause, true, eventResult)
    bahamut.quest.refreshENpcs(section.activeQuest)
    if Action.isOutcome(outcome) and outcome.kind == Action.Outcome.Fallback then
        return Action.makeOutcome(Action.Outcome.NoAction)
    end

    return outcome
end

local function routeEventCompletionAfterResume(
    player, npc, npcName, eventName, outcome, selected)
    if not isResumedEventCoroutine() then
        return
    end

    local started = startedOutcome(outcome)
    if started == nil then
        return
    end

    -- eventName is the client trigger captured before the yield. A delegated
    -- event never lands in session state, so the outcome owns the real name.
    routeSectionCompletion(
        player, npc, npcName,
        started.eventName or eventName, 'coroutineComplete', selected)
end

function bahamut.questDispatch.tryRouteEvent(player, npc, npcName, defaultTopic)
    local handlerKey = eventHandlerKey(player)
    local eventName = currentEventName(player)
    local zoneId = concreteZone(player)

    if defaultTopic ~= nil and handlerKey == 'onTrigger' and
        (eventName == nil or eventName == 'talkDefault') then
        local topics = npc ~= nil and npc.getActorClassId ~= nil and
            bahamut.questDispatch._topics[npc:getActorClassId()] or {}
        return routeTalkCandidates(player, npc, topics or {}, npcName, defaultTopic)
    end

    -- An event start is not a completion, so a handler on this path finds no
    -- record and a transition attempted from it fails where it is written.
    local section = findMatchingSection(player, zoneId, npcName)

    -- A marker on this actor is the held hook quest's current objective, so
    -- its talk outranks offers and every section below the active tier. A
    -- class with topics keeps its menu, which already lists the hook first.
    local classTopics = npc ~= nil and npc.getActorClassId ~= nil and
        bahamut.questDispatch._topics[npc:getActorClassId()] or nil
    if handlerKey == 'onTrigger' and classTopics == nil and
        (section == nil or section.entry.priority < bahamut.questPriority.ACTIVE) then
        local hook, activeQuest = findQuestHookRoute(player, npc, handlerKey, true)
        if hook ~= nil then
            hook(player, activeQuest, npc)
            return true
        end
    end

    if section then
        local handler = section.entry.npc[handlerKey]
        if handler then
            local outcome = invokeWithCompletion(
                player, nil, handler, player, npc, section.activeQuest, eventName)
            routeEventCompletionAfterResume(player, npc, npcName, eventName, outcome)
            return eventRouteResult(outcome)
        end
    end

    local offer = findMatchingOffer(player, zoneId, npcName)
    if offer then
        local handler = offer.entry.npc[handlerKey]
        if handler then
            local outcome = invokeWithCompletion(
                player, nil, handler, player, npc, nil, eventName)
            return eventRouteResult(outcome)
        end
    end

    -- An NPC class with registered topics lists them beside the held quest.
    if handlerKey == 'onTrigger' then
        local topics = npc ~= nil and npc.getActorClassId ~= nil and
            bahamut.questDispatch._topics[npc:getActorClassId()] or nil
        if topics ~= nil then
            return routeTalkCandidates(player, npc, topics)
        end
    end

    -- Unmarked engine-hook talks and all pushes are the final fallback.
    if handlerKey == 'onTrigger' or handlerKey == 'onPush' then
        local hook, activeQuest = findQuestHookRoute(player, npc, handlerKey)
        if hook ~= nil then
            hook(player, activeQuest, npc)
            return true
        end
    end

    return false
end

-- Route event-finish handlers only from an eligible active section. The
-- handler receives the fixed eventFinish cause.
function bahamut.questDispatch.tryRouteEventFinish(
    player, npc, npcName, eventName)
    return routeSectionCompletion(
        player, npc, npcName,
        eventName or currentEventName(player), 'eventFinish')
end

function bahamut.questDispatch.tryRouteCoroutineComplete(
    player, npc, npcName, eventName)
    return routeSectionCompletion(
        player, npc, npcName,
        eventName or currentEventName(player), 'coroutineComplete')
end

-- A function-valued onSpawnGraphic answers per-state icons (retail hides
-- some bubbles during an errand). It receives the player and the owned quest.
local function resolveSpawnGraphic(entry, player)
    local graphic = entry.npc.onSpawnGraphic
    if type(graphic) == 'function' then
        return graphic(player, player:getQuest(entry.quest.questId))
    end

    return graphic
end

function bahamut.questDispatch.applySpawnGraphic(
    player, npc, npcName, clearUnmatched, allowChoices)
    local zoneId = concreteZone(player)
    local section = allowChoices and matchingEntries(bahamut.questDispatch._sections, player, zoneId, npcName, true)[1]
        or (not allowChoices and findMatchingSection(player, zoneId, npcName))
    local offer
    if section then
        local graphic = resolveSpawnGraphic(section.entry, player)
        if graphic ~= nil or clearUnmatched ~= false then
            npc:setQuestGraphic(player, graphic or bahamut.questGraphic.NONE)
            return true
        end

        -- A menu still lists an offer that outranks this unmarked section, so its marker shows.
        offer = allowChoices and matchingEntries(bahamut.questDispatch._offers, player, zoneId, npcName, false)[1]
        if not offer or offer.entry.priority <= section.entry.priority then
            return true
        end
    end

    offer = offer
        or (allowChoices and matchingEntries(bahamut.questDispatch._offers, player, zoneId, npcName, false)[1])
        or (not allowChoices and findMatchingOffer(player, zoneId, npcName))
    if offer then
        local graphic = resolveSpawnGraphic(offer.entry, player)
        if graphic ~= nil or clearUnmatched ~= false then
            npc:setQuestGraphic(player, graphic or bahamut.questGraphic.NONE)
        end

        return true
    end

    if clearUnmatched ~= false then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end

    return false
end

local function clearEntitySource(registry, sourcePath)
    local removed = 0
    for key, entity in pairs(registry) do
        if entity and entity._source == sourcePath then
            registry[key] = nil
            removed = removed + 1
        end
    end

    return removed
end

function bahamut.quest.clearFromSource(sourcePath)
    return clearEntitySource(bahamut.quest._byQuestId, sourcePath)
end

-- Owning character of a completion record. A live quest handle carries it,
-- and a stand-in with neither shares bucket 0, where the quest id still
-- separates the entries.
characterBucket = function(...)
    for index = 1, select('#', ...) do
        local source = select(index, ...)
        if source ~= nil then
            local characterId = source.characterId
            if type(characterId) ~= 'number' and
                type(source.getID) == 'function' then
                characterId = source:getID()
            end

            if type(characterId) == 'number' then
                return characterId
            end
        end
    end

    return 0
end

-- Named flag and counter writes persist immediately. Completion handlers
-- still refresh ENpc icons after state changes.
function bahamut.quest.refreshENpcs(activeQuest)
    -- Definitions without updateENpcs have no registered ENpcs to refresh.
    if activeQuest == nil or type(activeQuest.updateENpcs) ~= 'function' then
        return false
    end

    local ok, err = pcall(function()
        activeQuest:updateENpcs()
    end)
    if ok then
        return true
    end

    -- A tombstoned quest has nothing left to refresh. Every other failure is
    -- a real fault and must keep failing the hook.
    if type(err) == 'table' and err.kind == 'stale_handle' then
        return false
    end

    error(err, 0)
end

function bahamut.director.clearFromSource(sourcePath)
    return clearEntitySource(bahamut.director._byClassPath, sourcePath)
end

-- A zone table holds NPC entries plus the completion table shared by them.
local zoneCompletionKey = 'onFinish'

-- These belong to one NPC entry, never to the zone that holds it. A zone level
-- one would otherwise register as an NPC of that name and never fire.
local npcOnlyKeys =
{
    onTrigger = true,
    onPush = true,
    onEmote = true,
    onEventFinish = true,
    onCoroutineComplete = true,
    onSpawnGraphic = true,
    mandatory = true,
}

-- An NPC that answers one hook takes the action itself. The hook table stays
-- the form for an NPC with more than one.
local function npcHookTable(npcSpec)
    if bahamut.actionParser.isAction(npcSpec) then
        return { onTrigger = npcSpec }
    end

    return npcSpec
end

function Quest:addSection(spec, options)
    assert(type(spec) == 'table', 'Quest:addSection requires a spec table')
    -- The two forms hand their checks different arguments, so a file declares
    -- its sections one way or the other and never both.
    assert(rawget(self, sectionsDeclaredKey) == nil,
        'Quest:addSection is unavailable after a quest.sections literal')
    assert(spec.npcs == nil,
        'Quest:addSection no longer accepts npcs; use bahamut.zone keys')
    assert(spec.priority == nil or type(spec.priority) == 'number',
        'Quest:addSection priority must be a bahamut.questPriority value')
    local list = rawget(self, sectionListKey)
    if list == nil then
        list = {}
        rawset(self, sectionListKey, list)
    end

    local aliases = rawget(self, npcAliasesKey)
    local registered = false
    for zoneId, npcs in pairs(spec) do
        if type(zoneId) == 'number' then
            assert(type(npcs) == 'table',
                'Quest:addSection zone entries must be NPC-handler tables')
            registered = true
            for npcName, npcSpec in pairs(npcs) do
                assert(npcOnlyKeys[npcName] == nil, string.format(
                    'Quest:addSection zone entry %s belongs on an NPC', tostring(npcName)))
                if npcName ~= zoneCompletionKey then
                    local hookTable = npcHookTable(npcSpec)
                    local aliasNames = aliases and aliases[npcName]
                    if aliasNames ~= nil then
                        for _, aliasName in ipairs(aliasNames) do
                            -- A zone table writing both the group key and one
                            -- of its own members would double-register that
                            -- name with no signal which entry won.
                            assert(aliasName == npcName or npcs[aliasName] == nil,
                                string.format(
                                    'Quest:addSection zone entry declares both alias group %s and its member %s',
                                    tostring(npcName), tostring(aliasName)))
                            bahamut.questDispatch.registerSection(
                                self, spec, zoneId, aliasName, hookTable,
                                npcs, options)
                        end
                    else
                        bahamut.questDispatch.registerSection(
                            self, spec, zoneId, npcName, hookTable,
                            npcs, options)
                    end
                end
            end
        end
    end

    assert(registered, 'Quest:addSection requires bahamut.zone entries')
    list[#list + 1] = spec
end

function Quest:addOffer(spec)
    assert(type(spec) == 'table', 'Quest:addOffer requires a spec table')
    -- One declaration form per file, as with sections: an offer added after
    -- the literal would be invisible beside it in the read.
    assert(rawget(self, offersDeclaredKey) == nil,
        'Quest:addOffer is unavailable after a quest.offers literal')
    assert(spec.npcs == nil,
        'Quest:addOffer no longer accepts npcs; use bahamut.zone keys')
    assert(spec.priority == nil or type(spec.priority) == 'number',
        'Quest:addOffer priority must be a bahamut.questPriority value')
    local list = rawget(self, offerListKey)
    if list == nil then
        list = {}
        rawset(self, offerListKey, list)
    end

    local registered = false
    for zoneId, npcs in pairs(spec) do
        if type(zoneId) == 'number' then
            assert(type(npcs) == 'table',
                'Quest:addOffer zone entries must be NPC-handler tables')
            registered = true
            local aliases = rawget(self, npcAliasesKey)
            for npcName, npcSpec in pairs(npcs) do
                -- An offer never expands alias groups the way a section does,
                -- so an offer written against a group key registers under a
                -- name no actor answers and silently never routes.
                assert(aliases == nil or aliases[npcName] == nil,
                    string.format(
                        'Quest:addOffer %s is a declared npcAliases group; list its concrete actor names',
                        tostring(npcName)))
                -- Offer dispatch reads the same hook table a section does, so
                -- the bare-action form means the same thing on both sides.
                bahamut.questDispatch.registerOffer(
                    self, spec, zoneId, npcName, npcHookTable(npcSpec))
            end
        end
    end

    assert(registered, 'Quest:addOffer requires bahamut.zone entries')
    list[#list + 1] = spec
end

function Quest:progressEvent(eventId, ...)
    return self:event(eventId, ...):questActor(self.questId)
end

-- A range action has no dispatch record, so its caller must name the cause.
function Quest:advance(milestone, phase, counters)
    if type(phase) == 'table' then
        local range = phase
        return function(player, cause)
            assert(cause ~= nil, string.format(
                "Quest:advance range action for milestone '%s' requires an explicit cause ('eventFinish', 'coroutineComplete', or 'immediate')",
                tostring(milestone)))
            local result = self:transition(player,
                {
                    milestone = milestone,
                    prog = { from = range.from or self:getProg(player), to = range.to },
                    journal = { phase = range.to, counters = counters },
                    cause = cause,
                })
            if result == 'applied' then
                self:updateENpcs(player)
            end

            return result
        end
    end

    return self:transition(
        {
            milestone = milestone,
            prog = { to = phase },
            journal = { phase = phase, counters = counters },
        })
end

-- Adapts a phase-form transition for dispatch and refreshes ENpcs on success.
-- Range-form advances take a cause in the second slot and cannot use this.
function Quest:advanceHandler(action)
    return function(player, npc, activeQuest)
        local result = action(player, npc, activeQuest)
        if result == 'applied' then
            self:updateENpcs(player)
        end

        return result
    end
end

-- Extras overlay shared crowd routes and win on key collisions.
function Quest:crowdEvent(names, eventId, extras)
    assert(type(names) == 'table', 'Quest:crowdEvent requires a list of NPC names')
    local built = {}
    for _, name in ipairs(names) do
        built[name] = self:progressEvent(eventId)
    end

    if extras ~= nil then
        for key, value in pairs(extras) do
            built[key] = value
        end
    end

    return built
end

-- The opening chain's cross-quest handoff: complete the quest just finished,
-- grant the next one, delegate its opening line on the next quest's static
-- actor, announce the instance rules, and warp into its private area.
function Quest:beginNextQuest(spec)
    return function(player)
        player:completeQuest(spec.currentQuestId)
        player:addQuest(spec.nextQuestId)
        local nextQuest = getStaticActor(spec.nextActor)
        callClientFunction(player, 'delegateEvent', player, nextQuest, spec.nextStartEvent)
        player:sendGameMessage(nextQuest, spec.nextQuestText.INSTANCE_INTRO, bahamut.messageType.SYSTEM)
        player:sendGameMessage(nextQuest, spec.nextQuestText.INSTANCE_EXIT_RULE, bahamut.messageType.SYSTEM)
        player:endEvent()
        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', spec.warpIndex, 15, spec.x, spec.y, spec.z, spec.rot, spec.zone)
    end
end

-- A payout that hands the story on: complete this quest, grant the sequel,
-- then run the sequel's onStart, which addQuest never runs.
function Quest:completeAndStartSequel(player, sequelId, silent)
    player:completeQuest(self.questId)
    if silent then
        player:addQuest(sequelId, true)
    else
        player:addQuest(sequelId)
    end

    local sequel = Quest.getByQuestId(sequelId)
    if sequel ~= nil and sequel.onStart ~= nil then
        sequel.onStart(player, player:getQuest(sequelId))
    end
end

-- Names the quest whose kick armed the shared after-warp director, so its
-- notice routes past a lower-id holder of the same class path.
bahamut.quest.noticeKickerVar = 'quest_notice_kicker'

-- Preserve each declaring quest's client-sensitive start/add order. The
-- zone-in only projects and binds a login director already registered to
-- the zone it lands in, so a warp that crosses zones must name that zone.
function Quest:kickNoticeDirector(player, options)
    local classPath = rawget(self, 'afterWarpDirector')
    assert(type(classPath) == 'string' and classPath ~= '',
        'Quest:kickNoticeDirector requires a declared quest.afterWarpDirector')
    options = options or {}
    player:setCharVar(bahamut.quest.noticeKickerVar, self.questId)
    local director
    if options.zoneId ~= nil then
        assert(type(options.zoneId) == 'number',
            'Quest:kickNoticeDirector requires options.zoneId to be a number')
        local area = getWorldManager():getArea(options.zoneId)
        assert(area ~= nil, 'Quest:kickNoticeDirector options.zoneId names no registered zone')
        director = area:createDirector(classPath, false)
    else
        director = player:getZone():createDirector(classPath, false)
    end

    if options.startBeforeAdd then
        director:startDirector(true)
        player:addDirector(director)
    else
        player:addDirector(director)
        director:startDirector(true)
    end

    player:setLoginDirector(director)
    -- The first Notice Boolean stages a target on the client's fresh dispatch path.
    -- xivl-decomp:docs/event/notice-widget-lifetime.md#fresh-notice-dispatch
    player:kickEvent(director, 'noticeEvent', true)
end

-- Quest handles resolve definition-side methods in Lua.
bahamut.handleMethods = bahamut.handleMethods or {}

local function handleDefinition(activeQuest, context)
    local questId = activeQuest ~= nil and activeQuest.questId or nil
    -- A dead quest handle exposes no questId.
    assert(type(questId) == 'number', context .. ' requires an owned quest')

    local definition = Quest.getByQuestId(questId)
    assert(definition ~= nil, string.format(
        '%s found no quest definition for %d', context, questId))
    return definition
end

bahamut.handleMethods.quest =
{
    getFlag = function(activeQuest, flag)
        return handleDefinition(activeQuest, 'Quest:getFlag')
            :getFlag(activeQuest, flag)
    end,
    setFlag = function(activeQuest, flag, value)
        return handleDefinition(activeQuest, 'Quest:setFlag')
            :setFlag(activeQuest, flag, value)
    end,
}

-- The set-one-flag completion majority. Returning nothing keeps the outcome
-- NoAction, which is what an equivalent hand-written closure produces.
function Quest:setFlagAction(flag)
    local quest = self
    return function(_player, _npc, activeQuest)
        quest:setFlag(activeQuest, flag, true)
    end
end

local contentAreaFields =
{
    path = true,
    actor = true,
    content = true,
    director = true,
    contentZoneId = true,
    from = true,
    maxPartySize = true,
}

-- The client's party size bounds every content area's admission cap.
local contentMaxPartySizeLimit = 8

-- An absent from sources the area from the player's zone.
local contentAreaSources = { currentArea = true }

-- Named declarations support several areas with distinct directors.
local function resolveContentAreaSpec(quest, name)
    local named = quest.contentAreas
    local single = quest.contentArea
    assert(named == nil or type(named) == 'table',
        'Quest:createContentArea requires quest.contentAreas to be a table')
    assert(named == nil or single == nil,
        'Quest:createContentArea rejects quest.contentArea beside quest.contentAreas')

    if name ~= nil then
        assert(type(name) == 'string' and name ~= '',
            'Quest:createContentArea requires a content-area name')
        assert(named ~= nil, string.format(
            'Quest:createContentArea quest %s has no quest.contentAreas for %s',
            tostring(quest.questId), name))
        local spec = named[name]
        assert(type(spec) == 'table', string.format(
            'Quest:createContentArea quest %s declares no content area %s',
            tostring(quest.questId), name))
        return spec, name
    end

    assert(type(single) == 'table',
        'Quest:createContentArea requires quest.contentArea')
    return single, 'contentArea'
end

local function resolveMaxPartySize(spec, specName)
    local maxPartySize = spec.maxPartySize
    if maxPartySize == nil then
        return 1
    end

    assert(type(maxPartySize) == 'number' and maxPartySize % 1 == 0 and
        maxPartySize >= 1 and maxPartySize <= contentMaxPartySizeLimit,
        'Quest:createContentArea requires ' .. specName ..
        '.maxPartySize to be an integer from 1 to ' .. contentMaxPartySizeLimit)
    return maxPartySize
end

-- Returns the actor ids of the party members who enter beside the player, an
-- empty list for a solo entry, or nil plus a refusal code and, for an
-- unready member, that member's actor id.
function Quest:getContentEntrants(player, name)
    local spec, specName = resolveContentAreaSpec(self, name)
    local maxPartySize = resolveMaxPartySize(spec, specName)
    if maxPartySize == 1 then
        return {}
    end

    assert(player and player.getPartyEntrants,
        'Quest:getContentEntrants requires player:getPartyEntrants')
    local entrants, code, memberActorId = player:getPartyEntrants(maxPartySize)
    if entrants == nil then
        return nil, code, memberActorId
    end

    local actorIds = {}
    for _, entrant in ipairs(entrants) do
        actorIds[#actorIds + 1] = entrant.actorId
    end

    return actorIds
end

function Quest:createContentArea(player, name, entrants)
    local spec, specName = resolveContentAreaSpec(self, name)
    for key in pairs(spec) do
        assert(contentAreaFields[key] == true,
            'Quest:createContentArea received unknown field ' .. tostring(key))
    end

    for _, key in ipairs({ 'path', 'actor', 'content' }) do
        assert(type(spec[key]) == 'string' and spec[key] ~= '',
            'Quest:createContentArea requires ' .. specName .. '.' .. key)
    end

    local director = spec.director or self.directorClassPath
    assert(type(director) == 'string' and director ~= '',
        'Quest:createContentArea requires a director class path')
    assert(spec.contentZoneId == nil or
        (type(spec.contentZoneId) == 'number' and
            spec.contentZoneId % 1 == 0 and spec.contentZoneId > 0),
        'Quest:createContentArea requires ' .. specName ..
        '.contentZoneId to be a positive integer')
    assert(spec.from == nil or contentAreaSources[spec.from] == true,
        'Quest:createContentArea requires ' .. specName ..
        ".from to be 'currentArea'")
    local maxPartySize = resolveMaxPartySize(spec, specName)
    assert(entrants == nil or type(entrants) == 'table',
        'Quest:createContentArea requires entrants to be a list')
    local party = entrants ~= nil and #entrants > 0
    assert(not party or #entrants < maxPartySize,
        'Quest:createContentArea received more entrants than ' .. specName ..
        '.maxPartySize admits')
    -- A solo entry rechecks the live roster and cap, as the native party create
    -- does: a party the speaker came to lead during the prompt was never asked.
    if entrants ~= nil and not party and maxPartySize > 1 then
        local live = self:getContentEntrants(player, name)
        if live == nil or #live > 0 then
            return nil
        end
    end

    local factory
    if spec.from == 'currentArea' then
        factory = player and player.currentArea
        assert(factory ~= nil,
            'Quest:createContentArea requires player.currentArea')
    else
        assert(player and player.getZone,
            'Quest:createContentArea requires a player zone')
        factory = player:getZone()
    end

    assert(factory and factory.createContentArea,
        'Quest:createContentArea requires a zone content-area factory')

    -- The party form admits the listed members natively, all or none.
    if party then
        assert(factory.createPartyContentArea,
            'Quest:createContentArea requires a party content-area factory')
        if spec.contentZoneId ~= nil then
            return factory:createPartyContentArea(player, entrants,
                maxPartySize, spec.path, spec.actor, spec.content, director,
                spec.contentZoneId)
        end

        return factory:createPartyContentArea(player, entrants, maxPartySize,
            spec.path, spec.actor, spec.content, director)
    end

    -- The sixth argument selects the content zone and is recorded in the
    -- native dedup signature, so an undeclared zone omits it rather than
    -- passing nil.
    if spec.contentZoneId ~= nil then
        return factory:createContentArea(player, spec.path, spec.actor,
            spec.content, director, spec.contentZoneId)
    end

    return factory:createContentArea(
        player, spec.path, spec.actor, spec.content, director)
end

-- Completion provenance is framework-owned and isolated per character.
local completionByCharacter = {}
local armedCompletion = {}

function bahamut.quest.beginCompletion(player, completion)
    local key = characterBucket(player)
    local previous = completionByCharacter[key]
    completionByCharacter[key] = completion
    armedCompletion[key] = nil
    return previous
end

function bahamut.quest.endCompletion(player, previous)
    completionByCharacter[characterBucket(player)] = previous
end

-- Armed completion is consumed by the first transition that reads it.
function bahamut.quest.armCompletion(player, activeQuest, cause)
    armedCompletion[characterBucket(player)] =
    { activeQuest = activeQuest, cause = cause }
end

-- A dispatch record wins because beginCompletion clears any armed record.
function bahamut.quest.takeCompletion(player)
    local key = characterBucket(player)
    local completion = completionByCharacter[key]
    if completion ~= nil then
        return completion
    end

    completion = armedCompletion[key]
    armedCompletion[key] = nil
    return completion
end

-- Session start cannot inherit completion state from a dropped session.
function bahamut.quest.clearCompletions(characterId)
    if type(characterId) == 'number' then
        completionByCharacter[characterId] = nil
        armedCompletion[characterId] = nil
        selectedTalkByCharacter[characterId] = nil
    end
end

function bahamut.quest.resetCompletions()
    selectedTalkByCharacter = {}
    completionByCharacter = {}
    armedCompletion = {}
end

-- An abandon and re-add during a scene replaces the run that opened it. A step
-- after the scene acts only while that handle's run is still live at `prog`.
function bahamut.quest.isSameRun(quest, player, activeQuest, prog)
    return activeQuest ~= nil and activeQuest:isValid() and quest:getProg(player) == prog
end

-- Conditions in one callback share a single progress snapshot.
function bahamut.quest.progReader(quest, player)
    local value
    local read = false
    return function()
        if not read then
            read = true
            value = quest:getProg(player)
        end

        return value
    end
end

-- Conditional fields accept either a literal or a predicate.
local function conditionValue(condition, default, player, prog, activeQuest)
    if condition == nil then
        return default
    end

    if type(condition) == 'function' then
        return condition(player, prog(), activeQuest) == true
    end

    return condition == true
end

-- Unknown client-locked declaration keys fail at load.
local phaseFields = { enpcs = true, markers = true }
local enpcFields =
{
    enpc = true,
    icon = true,
    talk = true,
    emote = true,
    push = true,
    when = true,
    uniqueId = true,
}
local markerFields = { marker = true, when = true }

local function assertFields(entry, allowed, context)
    for key in pairs(entry) do
        assert(allowed[key] == true,
            context .. ' received unknown field ' .. tostring(key))
    end
end

-- An option-less ENpc row may use its bare enum value.
local function normalizeEnpcEntry(entry)
    if type(entry) == 'number' then
        return { enpc = entry }
    end

    return entry
end

-- A row's uniqueId scopes a shared trigger class to one alias actor. The
-- actor's alias row wins; a class-wide row covers it only without one.
local function effectiveEnpcEntry(enpcs, npc, classId)
    local actorName = npc.getName ~= nil and bahamut.npc.foldActorName(npc:getName()) or nil
    local classWide = nil
    for _, raw in ipairs(enpcs) do
        local entry = normalizeEnpcEntry(raw)
        if type(entry) == 'table' and entry.enpc == classId then
            if entry.uniqueId == nil then
                classWide = classWide or entry
            elseif actorName ~= nil and actorName == bahamut.npc.foldActorName(entry.uniqueId) then
                return entry
            end
        end
    end

    return classWide
end

local function phaseDeclaration(quest, activeQuest)
    local phases = rawget(quest, 'phases')
    if phases == nil or activeQuest == nil then
        return nil
    end

    return phases[activeQuest:getPhase()]
end

local function isMarkedRow(entry, player, prog, activeQuest)
    return (entry.icon == bahamut.questIcon.MAP or entry.icon == bahamut.questIcon.PLATE) and
        conditionValue(entry.when, true, player, prog, activeQuest)
end

-- A held engine-hook quest answers only for the actor classes its current
-- phase declares, so a hook quest never swallows an unrelated NPC's talk. A
-- push also needs the row's push gate: a trigger whose live condition is not
-- pushDefault (the archway's "in" box) fires whatever the row sends, so a
-- closed gate hands the push to the actor's template. markedOnly narrows the
-- match to a row whose live condition shows a quest marker on the actor.
findQuestHookRoute = function(player, npc, handlerKey, markedOnly)
    if npc == nil or npc.getActorClassId == nil or player.getQuest == nil then
        return nil
    end

    local isPush = handlerKey == 'onPush'
    local hookName = isPush and 'onPush' or 'onTalk'
    local classId = npc:getActorClassId()
    for questId, quest in pairs(bahamut.questDispatch._engineHookQuests) do
        local hook = rawget(quest, hookName)
        if hook ~= nil and player:hasQuest(questId) then
            local activeQuest = player:getQuest(questId)
            local declaration = phaseDeclaration(quest, activeQuest)
            local enpcs = declaration and declaration.enpcs
            if type(enpcs) == 'table' then
                local entry = effectiveEnpcEntry(enpcs, npc, classId)
                if entry ~= nil and (not isPush or conditionValue(entry.push, false, player,
                        bahamut.quest.progReader(quest, player), activeQuest)) and
                    (not markedOnly or isMarkedRow(entry, player,
                        bahamut.quest.progReader(quest, player), activeQuest)) then
                    return hook, activeQuest, quest
                end
            end
        end
    end

    return nil
end

local TOPICS_PER_PAGE = 4

-- Normal opt-in routes collect sections/offers before registered topics
-- and the existing default dialogue. A distinct held engine-hook route stays
-- first; isTalkTopicOffered may decline its place beside other candidates.
local function collectTalkCandidates(player, npc, topics, npcName, defaultTopic)
    local candidates = {}
    local questIds = {}
    if defaultTopic ~= nil then
        local zoneId = concreteZone(player)
        for _, registry in ipairs({ bahamut.questDispatch._sections, bahamut.questDispatch._offers }) do
            local isSection = registry == bahamut.questDispatch._sections
            local routes = matchingEntries(registry, player, zoneId, npcName, isSection)

            for _, route in ipairs(routes) do
                local entry = route.entry
                if entry.npc.onTrigger ~= nil and not questIds[entry.quest.questId] then
                    questIds[entry.quest.questId] = true
                    candidates[#candidates + 1] =
                    {
                        kind = 'quest',
                        identity = entry,
                        progress = bahamut.quest.progReader(entry.quest, player)(),
                        phase = route.activeQuest and route.activeQuest:getPhase(),
                        mandatory = entry.npc.mandatory == true,
                        actor = route.activeQuest or getStaticActorById(
                            bahamut.actorId.QUEST_MASK + entry.quest.questId),
                        run = function()
                            local eventName = currentEventName(player)
                            local key = characterBucket(player)
                            local previous = selectedTalkByCharacter[key]
                            selectedTalkByCharacter[key] =
                            {
                                section = isSection and route or nil,
                                npcName = npcName,
                                actorId = npc.getID and npc:getID(),
                            }
                            local ok, outcome = pcall(invokeWithCompletion, player, nil,
                                entry.npc.onTrigger, player, npc, route.activeQuest, eventName)
                            selectedTalkByCharacter[key] = previous
                            if not ok then error(outcome, 0) end

                            if isSection then
                                routeEventCompletionAfterResume(player, npc, npcName, eventName, outcome, route)
                            end
                        end,
                    }
                end
            end
        end
    end

    for _, topic in ipairs(topics) do
        if topic.check(player, npc) == true then
            candidates[#candidates + 1] =
            {
                kind = 'topic',
                identity = topic,
                actor = getStaticActor(topic.staticActor),
                run = function() topic.onTrigger(player, npc) end,
            }
        end
    end

    local hook, activeQuest, quest = findQuestHookRoute(player, npc, 'onTrigger')
    if hook ~= nil and not questIds[quest.questId] then
        local offered = rawget(quest, 'isTalkTopicOffered')
        if #candidates == 0 or offered == nil or offered(player, activeQuest, npc) == true then
            table.insert(candidates, 1,
                {
                    kind = 'quest',
                    identity = quest,
                    actor = activeQuest,
                    run = function() hook(player, activeQuest, npc) end,
                })
        end
    end

    if defaultTopic ~= nil and
        (defaultTopic.check == nil or defaultTopic.check(player, npc) == true) then
        candidates[#candidates + 1] =
        {
            kind = 'topic',
            identity = defaultTopic,
            actor = getStaticActor(defaultTopic.staticActor),
            run = function() defaultTopic.onTrigger(player, npc) end,
        }
    end

    return candidates
end

-- How many quests would take this talk, so an NPC script can open its menu only
-- when the player has a choice to make.
function bahamut.questDispatch.countTalkQuests(player, npc, npcName)
    local noTopic = { check = function() return false end }
    local count = 0
    for _, candidate in ipairs(collectTalkCandidates(player, npc, {}, npcName, noTopic)) do
        if candidate.kind == 'quest' then
            count = count + 1
        end
    end

    return count
end

-- NpcBaseClass.switchEvent(q1..q4, page, pageCount, textBase) lists four
-- actors a page under ui text 1009, naming each row by xtx/quest of the
-- actor's static id, and answers (nav, index): nav 0 picks the 1-based row,
-- nav -1 is Quit or Cancel, nav > 0 is the page to show next. A quest handle
-- and a static actor both reach the wire as actor params and nil as nil
-- (src/map/lua/lua_host_runtime.cpp makeRuntimeActionArgument). Retail video
-- OWDtEYiAsrY 00:02:56 shows two rows and no Quit row, while the 1.23b
-- switchEvent appends ui text 1049 "Quit." for two or more; the delta is open.
local function chooseTalkCandidate(player, candidates)
    local pageCount = math.ceil(#candidates / TOPICS_PER_PAGE)
    local page = 1
    while true do
        local first = (page - 1) * TOPICS_PER_PAGE
        local function actorAt(slot)
            local candidate = candidates[first + slot]
            return candidate ~= nil and candidate.actor or nil
        end
        local nav, index = callClientFunction(player, 'switchEvent',
            actorAt(1), actorAt(2), actorAt(3), actorAt(4), page, pageCount,
            bahamut.uiText.SELECT_TOPIC_CONVERSATION)
        if nav == 0 then
            return type(index) == 'number' and index % 1 == 0 and
                index >= 1 and index <= TOPICS_PER_PAGE and candidates[first + index] or nil
        elseif type(nav) == 'number' and nav % 1 == 0 and nav >= 1 and nav <= pageCount then
            page = nav
        else
            return nil
        end
    end
end

-- Mandatory candidates run without a prompt; otherwise a lone quest runs directly and
-- any topic prompts selection.
routeTalkCandidates = function(player, npc, topics, npcName, defaultTopic)
    local candidates = collectTalkCandidates(player, npc, topics, npcName, defaultTopic)
    if #candidates == 0 then
        return false
    end

    for _, candidate in ipairs(candidates) do
        if candidate.mandatory then
            candidate.run()
            return true
        end
    end

    local zoneId = concreteZone(player)
    local eventName = currentEventName(player)
    local eventType = player.getEventType and player:getEventType()
    local actorId = npc.getID and npc:getID()
    local chosen = candidates[1]
    if #candidates > 1 or chosen.kind == 'topic' then
        chosen = chooseTalkCandidate(player, candidates)
        if chosen == nil then
            player:endEvent()
            return true
        end
    end

    local liveNpc = npc
    if actorId ~= nil and player.getActorInInstance then
        liveNpc = player:getActorInInstance(actorId)
    end

    if concreteZone(player) ~= zoneId or currentEventName(player) ~= eventName or
        (player.getEventType and player:getEventType()) ~= eventType or
        liveNpc == nil or (actorId ~= nil and liveNpc:getID() ~= actorId) then
        player:endEvent()
        return true
    end

    local currentTopics = liveNpc.getActorClassId and
        bahamut.questDispatch._topics[liveNpc:getActorClassId()] or {}
    local currentCandidates = collectTalkCandidates(player, liveNpc, currentTopics or {}, npcName, defaultTopic)
    for _, current in ipairs(currentCandidates) do
        if current.mandatory and not rawequal(current.identity, chosen.identity) then
            player:endEvent()
            return true
        end
    end

    for _, current in ipairs(currentCandidates) do
        if rawequal(current.identity, chosen.identity) and
            current.progress == chosen.progress and current.phase == chosen.phase then
            current.run()
            return true
        end
    end

    player:endEvent()
    return true
end

-- Icons and markers derive from the same phase declaration.
local function applyPhaseEnpcs(quest, player, activeQuest)
    local declaration = phaseDeclaration(quest, activeQuest)
    local enpcs = declaration and declaration.enpcs
    if enpcs == nil then
        return
    end

    local prog = bahamut.quest.progReader(quest, player)
    if type(enpcs) == 'function' then
        enpcs(player, prog(), activeQuest)
        return
    end

    for _, raw in ipairs(enpcs) do
        local entry = normalizeEnpcEntry(raw)
        local active = conditionValue(entry.when, true, player, prog, activeQuest)
        activeQuest:setENpc(
            entry.enpc,
            active and (entry.icon or bahamut.questIcon.NONE) or bahamut.questIcon.NONE,
            conditionValue(entry.talk, true, player, prog, activeQuest),
            conditionValue(entry.emote, false, player, prog, activeQuest),
            conditionValue(entry.push, false, player, prog, activeQuest),
            entry.uniqueId)
    end
end

local function collectPhaseMarkers(quest, player, activeQuest)
    local declaration = phaseDeclaration(quest, activeQuest)
    local markers = declaration and declaration.markers
    if markers == nil then
        return {}
    end

    local prog = bahamut.quest.progReader(quest, player)
    local emitted = {}
    for _, entry in ipairs(markers) do
        if type(entry) == 'table' then
            if conditionValue(entry.when, true, player, prog, activeQuest) then
                emitted[#emitted + 1] = entry.marker
            end
        else
            emitted[#emitted + 1] = entry
        end
    end

    return emitted
end

local function consumePhases(quest, phases)
    assert(type(phases) == 'table', 'quest.phases requires a table')
    for phase, declaration in pairs(phases) do
        local context = string.format('quest.phases[%s]', tostring(phase))
        assertFields(declaration, phaseFields, context)

        local enpcs = declaration.enpcs
        if enpcs ~= nil and type(enpcs) ~= 'function' then
            assert(type(enpcs) == 'table', context .. '.enpcs must be a list or a function')
            for _, raw in ipairs(enpcs) do
                local entry = normalizeEnpcEntry(raw)
                assert(type(entry) == 'table',
                    context .. '.enpcs needs a bahamut.enpcClass member or a table for each entry')
                assertFields(entry, enpcFields, context .. '.enpcs')
                -- A mistyped enum path reads nil, which would reach the wire as
                -- a missing icon instead of failing, so the id is checked here.
                assert(type(entry.enpc) == 'number',
                    context .. '.enpcs needs a bahamut.enpcClass member for enpc')
                assert(entry.uniqueId == nil or type(entry.uniqueId) == 'string',
                    context .. '.enpcs uniqueId must be an actor alias string')
            end
        end

        local markers = declaration.markers
        if markers ~= nil then
            assert(type(markers) == 'table',
                context .. '.markers must be a list of marker ids; gate one with when')
            for _, entry in ipairs(markers) do
                if type(entry) == 'table' then
                    assertFields(entry, markerFields, context .. '.markers')
                    -- A nil marker would drop out of the journal silently.
                    assert(type(entry.marker) == 'number',
                        context .. '.markers needs a bahamut.journalMarker member for marker')
                else
                    assert(type(entry) == 'number',
                        context .. '.markers needs a bahamut.journalMarker member')
                end
            end
        end
    end

    rawset(quest, 'phases', phases)

    if quest.questId then
        bahamut.questDispatch._engineHookQuests[quest.questId] = quest
    end

    -- Hand-written callbacks override derived phase behavior.
    if rawget(quest, 'onStateChange') == nil then
        rawset(quest, 'onStateChange', function(player, activeQuest)
            applyPhaseEnpcs(quest, player, activeQuest)
        end)
    end

    if rawget(quest, 'getJournalMarkers') == nil then
        rawset(quest, 'getJournalMarkers', function(player, activeQuest)
            return unpack(collectPhaseMarkers(quest, player, activeQuest))
        end)
    end
end

-- Alias groups expand only when a section uses their group key.
local function consumeNpcAliases(quest, value)
    assert(type(value) == 'table', 'quest.npcAliases requires a table')
    assert(rawget(quest, npcAliasesKey) == nil,
        'quest.npcAliases must be the only alias declaration in a file')
    assert(rawget(quest, sectionListKey) == nil and
        rawget(quest, sectionsDeclaredKey) == nil,
        'quest.npcAliases must be declared before sections')
    for groupKey, names in pairs(value) do
        assert(type(groupKey) == 'string' and groupKey ~= '',
            'quest.npcAliases keys must be non-empty strings')
        assert(type(names) == 'table' and #names > 0, string.format(
            'quest.npcAliases[%s] must be a non-empty list of names', tostring(groupKey)))
        for _, name in ipairs(names) do
            assert(type(name) == 'string' and name ~= '', string.format(
                'quest.npcAliases[%s] entries must be non-empty strings', tostring(groupKey)))
        end
    end

    rawset(quest, npcAliasesKey, value)
end

-- Declared sections default to the active quest tier.
local function consumeSections(quest, literal)
    assert(type(literal) == 'table', 'quest.sections requires a table')
    assert(rawget(quest, sectionListKey) == nil,
        'quest.sections must be the only section declaration in a file')
    local count = 0
    for _ in pairs(literal) do
        count = count + 1
    end

    assert(count == #literal, 'quest.sections must be a list of section tables')

    local options =
    {
        defaultPriority = bahamut.questPriority.ACTIVE,
        checkArgs = 'prog',
    }
    rawset(quest, sectionListKey, {})
    for index, spec in ipairs(literal) do
        assert(type(spec) == 'table',
            string.format('quest.sections[%d] must be a section table', index))
        quest:addSection(spec, options)
    end

    rawset(quest, sectionsDeclaredKey, true)
end

-- Offers share section registration but take player-only checks.
local function consumeOffers(quest, literal)
    assert(type(literal) == 'table', 'quest.offers requires a table')
    assert(rawget(quest, offerListKey) == nil,
        'quest.offers must be the only offer declaration in a file')
    local count = 0
    for _ in pairs(literal) do
        count = count + 1
    end

    assert(count == #literal, 'quest.offers must be a list of offer tables')

    rawset(quest, offerListKey, {})
    for index, spec in ipairs(literal) do
        assert(type(spec) == 'table',
            string.format('quest.offers[%d] must be an offer table', index))
        quest:addOffer(spec)
    end

    rawset(quest, offersDeclaredKey, true)
end

-- Reward fields are closed so a typo cannot silently skip payment.
local rewardFields =
{
    exp = true,
    gil = true,
    seal_company = true,
    seal_amount = true,
    items = true,
    crystals = true,
    keyItems = true,
    commands = true,
    npcLinkshells = true,
    consume = true,
}

local rewardItemFields =
{
    itemId = true,
    quantity = true,
    quality = true,
}

local consumeItemFields =
{
    itemId = true,
    quantity = true,
    package = true,
}

-- The settle transaction caps a handoff at four item rows.
local maxConsumeEntries = 4

local function consumeRewards(quest, rewards)
    assert(type(rewards) == 'table', 'quest.rewards requires a table')
    for milestone, reward in pairs(rewards) do
        local context = string.format('quest.rewards[%s]', tostring(milestone))
        assert(type(milestone) == 'string' and
            milestone:find(':', 1, true) ~= nil,
            'quest.rewards keys must be namespaced transition milestones')
        assert(type(reward) == 'table', context .. ' must be a reward table')
        assertFields(reward, rewardFields, context)
        if reward.items ~= nil then
            assert(type(reward.items) == 'table', context .. '.items must be a list')
            local entries = 0
            for _, item in ipairs(reward.items) do
                entries = entries + 1
                assert(type(item) == 'table', context .. '.items entries must be tables')
                assertFields(item, rewardItemFields, context .. '.items')
                -- A mistyped enum path reads nil and would grant nothing.
                assert(type(item.itemId) == 'number',
                    context .. '.items needs a bahamut.item member for itemId')
            end

            local keys = 0
            for _ in pairs(reward.items) do
                keys = keys + 1
            end

            -- A map-shaped or empty declaration would silently pay nothing.
            assert(entries > 0 and entries == keys,
                context .. '.items must be a non-empty list of item tables')
        end

        if reward.crystals ~= nil then
            -- The native settle transaction does not read this field.
            assert(rawget(quest, 'settlement') ~= 'native',
                context .. ".crystals cannot be paid by quest.settlement = 'native'")
            assert(type(reward.crystals) == 'table' and #reward.crystals > 0,
                context .. '.crystals must be a non-empty list')
            for _, crystal in ipairs(reward.crystals) do
                -- A mistyped enum path reads nil and would grant nothing.
                assert(type(crystal.itemId) == 'number' and type(crystal.quantity) == 'number',
                    context .. '.crystals needs a bahamut.item member and a quantity')
            end
        end

        if reward.keyItems ~= nil then
            -- The native settle transaction does not read this field.
            assert(rawget(quest, 'settlement') ~= 'native',
                context .. ".keyItems cannot be paid by quest.settlement = 'native'")
            assert(type(reward.keyItems) == 'table', context .. '.keyItems must be a list')
            local entries = 0
            for _, itemId in ipairs(reward.keyItems) do
                entries = entries + 1
                -- A mistyped enum path reads nil and would grant nothing.
                assert(type(itemId) == 'number',
                    context .. '.keyItems needs a bahamut.item member')
            end

            local keys = 0
            for _ in pairs(reward.keyItems) do
                keys = keys + 1
            end

            assert(entries > 0 and entries == keys,
                context .. '.keyItems must be a non-empty list of key item ids')
        end

        if reward.commands ~= nil then
            assert(type(reward.commands) == 'table', context .. '.commands must be a list')
            local entries = 0
            for _, commandId in ipairs(reward.commands) do
                entries = entries + 1
                -- A mistyped enum path reads nil and would teach nothing.
                assert(type(commandId) == 'number',
                    context .. '.commands needs a bahamut.command member')
            end

            local keys = 0
            for _ in pairs(reward.commands) do
                keys = keys + 1
            end

            assert(entries > 0 and entries == keys,
                context .. '.commands must be a non-empty list of command ids')
        end

        if reward.npcLinkshells ~= nil then
            assert(type(reward.npcLinkshells) == 'table', context .. '.npcLinkshells must be a list')
            local entries = 0
            for _, linkshellId in ipairs(reward.npcLinkshells) do
                entries = entries + 1
                -- A mistyped enum path reads nil and would grant nothing.
                assert(type(linkshellId) == 'number',
                    context .. '.npcLinkshells needs a bahamut.npcLinkshell member')
            end

            local keys = 0
            for _ in pairs(reward.npcLinkshells) do
                keys = keys + 1
            end

            assert(entries > 0 and entries == keys,
                context .. '.npcLinkshells must be a non-empty list of NPC linkshell ids')
        end

        if reward.consume ~= nil then
            -- Only the native transaction takes the items with the payment. A Lua
            -- removal could land without the completion, or twice.
            assert(rawget(quest, 'settlement') == 'native',
                context .. ".consume requires quest.settlement = 'native' declared above quest.rewards")
            assert(type(reward.consume) == 'table', context .. '.consume must be a list')
            local entries = 0
            for _, item in ipairs(reward.consume) do
                entries = entries + 1
                assert(type(item) == 'table', context .. '.consume entries must be tables')
                assertFields(item, consumeItemFields, context .. '.consume')
                assert(type(item.itemId) == 'number',
                    context .. '.consume needs a bahamut.item member for itemId')
                assert(type(item.package) == 'number',
                    context .. '.consume needs a bahamut.inventoryLocation member for package')
                assert(type(item.quantity) == 'number' and item.quantity >= 1 and
                    item.quantity == math.floor(item.quantity),
                    context .. '.consume quantity must be a positive integer')
            end

            local keys = 0
            for _ in pairs(reward.consume) do
                keys = keys + 1
            end

            assert(entries > 0 and entries == keys and entries <= maxConsumeEntries,
                context .. '.consume must be a list of one to four item tables')
        end
    end

    rawset(quest, 'rewards', rewards)
end

-- Opening fields are closed because unknown keys silently skip client stages.
local openingTutorialFields =
{
    magicEvent = true,
    battleEvent = true,
    followupEvent = true,
    finalEvent = true,
    attentionValue = true,
    flow = true,
    magicWaitInBranch = true,
    firstSpellMessage = true,
    minimumHpLock = true,
    engageMagic = true,
    engageBeforeTp = true,
    delegate = true,
    getQuest = true,
    milestone = true,
    prog = true,
    journal = true,
    onLeave = true,
    onReplay = true,
}

-- The framework owns the shared opening hook. City files declare data and exit.
function bahamut.quest.tutorialHook(quest)
    local tutorial = quest.openingTutorial
    assert(type(tutorial.onLeave) == 'function',
        'quest.openingTutorial requires an onLeave exit routine')
    local finish = quest:transition(
        {
            milestone = tutorial.milestone,
            prog = tutorial.prog,
            journal = tutorial.journal,
        })

    return function(player, actor, triggerName)
        local activeQuest =
            bahamut.tutorial.runOpening(player, actor, tutorial)
        if activeQuest == nil then
            return
        end

        if bahamut.instance.gmTutorialQuestVar ~= nil and
            player:getCharVar(bahamut.instance.gmTutorialQuestVar) == quest.questId then
            player:abandonQuest(activeQuest)
            player:setCharVar(bahamut.instance.gmTutorialQuestVar, 0)
            tutorial.onLeave(player)
        elseif finish:perform(player) == 'applied' then
            tutorial.onLeave(player)
        elseif tutorial.onReplay ~= nil then
            -- A replay still owes the kicked event its close.
            tutorial.onReplay(player)
        end
    end
end

local function consumeOpeningTutorial(quest, spec)
    assert(type(spec) == 'table', 'quest.openingTutorial requires a table')
    assertFields(spec, openingTutorialFields, 'quest.openingTutorial')
    if spec.firstSpellMessage ~= nil then
        assert(type(spec.firstSpellMessage) == 'table',
            'quest.openingTutorial.firstSpellMessage requires a table')
        assertFields(spec.firstSpellMessage, { text = true, sender = true },
            'quest.openingTutorial.firstSpellMessage')
        assert(type(spec.firstSpellMessage.text) == 'number' and
            type(spec.firstSpellMessage.sender) == 'number',
            'quest.openingTutorial.firstSpellMessage requires numeric text and sender')
    end

    if spec.getQuest == nil then
        local questId = quest.questId
        assert(type(questId) == 'number',
            'quest.openingTutorial requires quest.questId for its default lookup')
        spec.getQuest = function(player)
            return player:getQuest(questId)
        end
    end

    if spec.delegate == nil then
        spec.delegate = function(player, activeQuest, eventName)
            callClientFunction(player, 'delegateEvent', player, activeQuest,
                eventName, nil, nil, nil)
        end
    end

    rawset(quest, 'openingTutorial', spec)
    -- An exit routine enables the hook unless the quest supplied its own.
    if spec.onLeave ~= nil and rawget(quest, 'onEventStarted') == nil then
        rawset(quest, 'onEventStarted', bahamut.quest.tutorialHook(quest))
    end
end

local afterWarpQuestIdsByClassPath = {}

local function consumeAfterWarpDirector(quest, classPath)
    assert(type(classPath) == 'string' and classPath ~= '',
        'quest.afterWarpDirector requires a director class-path string')
    assert(type(quest.questId) == 'number',
        'quest.afterWarpDirector requires a quest with a numeric questId')
    rawset(quest, 'afterWarpDirector', classPath)
    local questIds = afterWarpQuestIdsByClassPath[classPath]
    if questIds == nil then
        questIds = {}
        afterWarpQuestIdsByClassPath[classPath] = questIds
    end

    local alreadyDeclared = false
    for _, declared in ipairs(questIds) do
        alreadyDeclared = alreadyDeclared or declared == quest.questId
    end

    if not alreadyDeclared then
        table.insert(questIds, quest.questId)
        table.sort(questIds)
    end

    -- Re-register because quest-file reload removes its owned director.
    local director = Director:new(classPath)
    director.onEventStarted = function(player, actor, triggerName)
        local function routeTo(questId)
            local definition = Quest.getByQuestId(questId)
            if player:hasQuest(questId) and definition ~= nil and
                definition.onNotice ~= nil then
                definition.onNotice(player, player:getQuest(questId), actor)
                return true
            end

            return false
        end

        -- Cleared before onNotice runs, so a notice that kicks again names its own kicker.
        local kicker = player:getCharVar(bahamut.quest.noticeKickerVar)
        if kicker ~= 0 then
            player:setCharVar(bahamut.quest.noticeKickerVar, 0)
            for _, questId in ipairs(questIds) do
                if questId == kicker and routeTo(questId) then
                    return
                end
            end
        end

        for _, questId in ipairs(questIds) do
            if routeTo(questId) then
                return
            end
        end

        -- The round-trip clears the client's kick-armed loading veil.
        player:endEvent()
    end
end

-- NPC linkshell packs and advances are keyed by journal phase. See the quest guide.
-- Advances run inline because a retail pearl read has no follow-up update.
local npcLsFlowFields = { sender = true, packs = true, advances = true, onFirstRead = true }
local npcLsAdvanceFields = { to = true, milestone = true, when = true }

local function consumeNpcLsFlow(quest, spec)
    assert(type(spec) == 'table', 'quest.npcLsFlow requires a table')
    assertFields(spec, npcLsFlowFields, 'quest.npcLsFlow')
    assert(type(spec.packs) == 'table', 'quest.npcLsFlow requires spec.packs')
    assert(type(spec.sender) == 'number', 'quest.npcLsFlow requires spec.sender')
    if spec.advances ~= nil then
        for phase, advance in pairs(spec.advances) do
            local context = 'quest.npcLsFlow advances[' .. tostring(phase) .. ']'
            assert(type(advance) == 'table', context .. ' requires a table')
            assertFields(advance, npcLsAdvanceFields, context)
            assert(type(advance.milestone) == 'string',
                context .. ' requires a milestone')
        end
    end

    rawset(quest, 'npcLsFlow', spec)

    local function getPack(phase, player, activeQuest)
        local pack = spec.packs[phase]
        if type(pack) == 'function' then
            return pack(player, activeQuest)
        end

        return pack
    end

    local function isAdvanceApplicable(advance, player, activeQuest)
        if advance.when == nil then
            return true
        end

        return advance.when(player, activeQuest) == true
    end

    local function runAdvance(phase, player, activeQuest)
        local advance = spec.advances and spec.advances[phase]
        if advance == nil or not isAdvanceApplicable(advance, player, activeQuest) then
            return
        end

        -- NPC linkshell advances use the resumed coroutine's completion cause.
        quest:transition(player,
            {
                milestone = advance.milestone,
                prog = { from = phase, to = advance.to },
                journal = { phase = advance.to },
                cause = 'coroutineComplete',
            })
    end

    rawset(quest, 'onNpcLS', function(player, activeQuest, from, msgStep)
        local phase = activeQuest:getPhase()
        if from == 1 then
            local pack = getPack(phase, player, activeQuest)
            if pack == nil then
                player:endEvent()
                return
            end

            player:sendGameMessageLocalizedDisplayName(
                activeQuest, pack[msgStep], bahamut.messageType.NPC_LINKSHELL, spec.sender)
            if msgStep >= #pack then
                activeQuest:endOfNpcLsMsgs()
            else
                activeQuest:readNpcLsMsg()
            end

            -- onFirstRead may itself yield (the tutorial widget's wait), so a
            -- false return aborts here: the parked handle may already be gone, and
            -- nothing past that point is safe to run against it.
            if spec.onFirstRead ~= nil and
                spec.onFirstRead(player, activeQuest, phase) == false then
                return
            end

            runAdvance(phase, player, activeQuest)
        end

        player:endEvent()
        activeQuest:updateENpcs()
    end)
end

-- A quest owns every director class its content areas declare, so the
-- declaration registers the classes the constructor did not: director routing
-- must never depend on content aliasing itself into the registry.
local function consumeContentAreas(quest, value)
    assert(type(value) == 'table',
        'quest.contentAreas requires a table of named declarations')
    rawset(quest, 'contentAreas', value)
    for _, entry in pairs(value) do
        if type(entry) == 'table' and entry.director ~= nil then
            bahamut.director._byClassPath[entry.director] = quest
        end
    end
end

-- The declaration only ever records the content handler. quest.lua's __index
-- is what synthesizes the CharVar-clearing wrapper every read of the public
-- name sees.
local function newLifecycleClearConsumer(key, handlerKey)
    return function(quest, contentHandler)
        assert(contentHandler == nil or type(contentHandler) == 'function',
            'quest.' .. key .. ' must be a function')
        rawset(quest, handlerKey, contentHandler)
    end
end

local consumeOnAbandonQuest =
    newLifecycleClearConsumer('onAbandonQuest', onAbandonQuestHandlerKey)
local consumeOnCompleteQuest =
    newLifecycleClearConsumer('onCompleteQuest', onCompleteQuestHandlerKey)

-- Declaration keys the framework acts on are consumed where content writes
-- them: one assignment per declaration is the content grammar, and there is no
-- end-of-file hook a registration pass could run in.
local declarationConsumers =
{
    npcAliases = consumeNpcAliases,
    sections = consumeSections,
    offers = consumeOffers,
    phases = consumePhases,
    rewards = consumeRewards,
    npcLsFlow = consumeNpcLsFlow,
    afterWarpDirector = consumeAfterWarpDirector,
    openingTutorial = consumeOpeningTutorial,
    contentAreas = consumeContentAreas,
    onAbandonQuest = consumeOnAbandonQuest,
    onCompleteQuest = consumeOnCompleteQuest,
}

function Quest.__newindex(quest, key, value)
    local consume = declarationConsumers[key]
    if consume ~= nil then
        consume(quest, value)
        return
    end

    rawset(quest, key, value)
end
