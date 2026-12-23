-----------------------------------
-- GM Commands
-- Messages, argument resolution and quest reset shared by the GM command scripts.
-----------------------------------

bahamut                                 = bahamut or {}
bahamut.gmCommands                      = bahamut.gmCommands or {}

-- Status effect storage ids: the native 200000 base plus a 16-bit id.
bahamut.gmCommands.STATUS_EFFECT_ID_MIN = 200000
bahamut.gmCommands.STATUS_EFFECT_ID_MAX = 265535

local function senderFor(command)
    return '[' .. command .. '] '
end

local function usageLine(command, params)
    if params == nil or params == '' then
        return 'Usage: !' .. command
    end

    return 'Usage: !' .. command .. ' ' .. params
end

-- An argument can carry auto-translate control bytes, which never go back to chat.
local function printable(message)
    return (string.gsub(message, '[%z\1-\9\11-\31\127]', '?'))
end

-- Success and status lines use the system channel.
function bahamut.gmCommands.info(player, command, message)
    player:sendMessage(bahamut.messageType.SYSTEM, senderFor(command), printable(message))
end

-- A refusal that needs no usage hint, such as a dead target.
function bahamut.gmCommands.error(player, command, message)
    player:sendMessage(bahamut.messageType.SYSTEM_ERROR, senderFor(command), printable(message))
end

-- Rejected input: the sentence naming the problem, then the usage line.
function bahamut.gmCommands.usageError(player, command, params, message)
    bahamut.gmCommands.error(player, command, message)
    bahamut.gmCommands.error(player, command, usageLine(command, params))
end

-- Returns fail(player, message) bound to one command's usage line.
function bahamut.gmCommands.usageReporter(command, params)
    return function(player, message)
        bahamut.gmCommands.usageError(player, command, params, message)
    end
end

-- Returns true when the caller's GM level reaches level. Otherwise it refuses
-- as "<verb> needs GM level <level>." and returns false. A command file's
-- permission stays the lowest level of its verbs.
function bahamut.gmCommands.requireGmLevel(player, command, verb, level)
    if player:getGmLevel() >= level then
        return true
    end

    bahamut.gmCommands.error(player, command, string.format('%s needs GM level %d.', verb, level))
    return false
end

-- Formats the rejected value for the end of a requirement sentence, such as
-- "must be 1 to 5 (got 9)". Returns '' when nothing was supplied.
function bahamut.gmCommands.got(value)
    if value == nil then
        return ''
    end

    if type(value) == 'number' then
        return string.format(' (got %.14g)', value)
    end

    return ' (got "' .. tostring(value) .. '")'
end

-- Refuses a GM self-move until the caller is ready for a position change, as
-- !pos does for its target. Returns true when it refused.
function bahamut.gmCommands.refuseUnreadyMove(player, command)
    if player:isReadyForPositionChange() == true then
        return false
    end

    bahamut.gmCommands.error(player, command, 'You are not ready to move. Retry shortly.')
    return true
end

function bahamut.gmCommands.playerNotFound(name)
    return string.format('Player "%s" is not connected in this world.', tostring(name))
end

-- How resolvePlayer picks a target when no name is given.
bahamut.gmCommands.targetMode =
{
    SELF          = 'self',
    CURSOR_PLAYER = 'cursorPlayer',
    CURSOR_ACTOR  = 'cursorActor',
}

-- Splits "<amount> [player]" into the amount text and the player name (nil
-- when absent). Both are nil for a missing or blank argument.
function bahamut.gmCommands.parseAmountTarget(argument)
    if argument == nil then
        return nil, nil
    end

    local amountText, targetName = string.match(argument, '^%s*(%S+)%s*(.-)%s*$')
    if targetName == '' then
        targetName = nil
    end

    return amountText, targetName
end

-- Returns the named connected player. With no name, targetMode picks the
-- caller (SELF), the caller's cursor target when it is a player
-- (CURSOR_PLAYER), or the cursor target of any kind (CURSOR_ACTOR), falling
-- back to the caller. Returns nil and the refusal text for an unknown name.
function bahamut.gmCommands.resolvePlayer(caller, name, targetMode)
    if name ~= nil then
        local target = getWorldManager():getPCInWorld(name)
        if target == nil then
            return nil, bahamut.gmCommands.playerNotFound(name)
        end

        return target
    end

    local modes = bahamut.gmCommands.targetMode
    if targetMode == modes.CURSOR_PLAYER then
        local cursorTarget = caller:getCursorTarget()
        if cursorTarget ~= nil and cursorTarget.className == 'Player' then
            return cursorTarget
        end
    elseif targetMode == modes.CURSOR_ACTOR then
        local cursorTarget = caller:getCursorTarget()
        if cursorTarget ~= nil then
            return cursorTarget
        end
    end

    return caller
end

function bahamut.gmCommands.trim(value)
    return string.match(value, '^%s*(.-)%s*$')
end

function bahamut.gmCommands.isPlainText(value)
    for index = 1, #value do
        local byte = string.byte(value, index)
        if byte < 32 or byte > 126 then
            return false
        end
    end

    return true
end

-- Returns the zone a typed destination names by id or by name, else nil.
function bahamut.gmCommands.zoneDestination(text)
    local worldManager = getWorldManager()
    local zoneId = tonumber(text)
    if zoneId == nil then
        zoneId = worldManager:getZoneIdByName(text)
    end

    if zoneId == nil or zoneId == 0 or worldManager:getArea(zoneId) == nil then
        return nil
    end

    return zoneId
end

-- Sends a player to the zone's entrance, or to its origin when it has none.
function bahamut.gmCommands.moveToZone(target, zoneId)
    local worldManager = getWorldManager()
    local entranceId = worldManager:getZoneEntranceId(zoneId)
    if entranceId ~= nil and entranceId ~= 0 then
        worldManager:changeZone(target, entranceId)
    else
        worldManager:changeZone(target, nil, 0, bahamut.spawn.ANIM1, 0.000, 0.000, 0.000, 0.000, zoneId)
    end
end

function bahamut.gmCommands.notOnThisProcess(name)
    return string.format('%s is not on this map process.', tostring(name))
end

-- Returns the caller for a nil name, else the named player on this map
-- process, or nil and the refusal text.
function bahamut.gmCommands.resolveLocalPlayer(caller, name)
    if name == nil then
        return caller
    end

    local target = getWorldManager():getPCInWorld(name)
    if target == nil then
        return nil, bahamut.gmCommands.notOnThisProcess(name)
    end

    return target
end

-- Returns the leader's party roster for a party command. The leader
-- is the named player on this map process, else the caller. Refuses and returns
-- nil when the leader is not here or has no party of two or more.
function bahamut.gmCommands.partyRoster(player, command, leaderName)
    local leader, problem = bahamut.gmCommands.resolveLocalPlayer(player, leaderName)
    if leader == nil then
        bahamut.gmCommands.error(player, command, problem)
        return nil
    end

    local roster = leader:getPartyRoster()
    if roster == nil or #roster.members < 2 then
        bahamut.gmCommands.error(player, command, string.format('%s is not in a party.', leader:getName()))
        return nil
    end

    return roster
end

-- Returns the handle of a roster member on this map process, else nil and the
-- refusal text. A member on another process shows by actor id only.
function bahamut.gmCommands.partyMember(player, member)
    if member.actorId == player.actorId then
        return player
    end

    if not member.isLocal then
        return nil, bahamut.gmCommands.notOnThisProcess(string.format('0x%X', member.actorId))
    end

    local handle = getWorldManager():getPCInWorld(member.name)
    if handle == nil then
        return nil, bahamut.gmCommands.notOnThisProcess(member.name)
    end

    return handle
end

-- True when the player stands in content or a private area. The caller reads
-- its own methods, and another player's handle answers through getContentState.
function bahamut.gmCommands.inContentOrPrivateArea(caller, player)
    if player.actorId == caller.actorId then
        return caller:getContentGroupId() ~= 0 or caller:getPrivateArea() ~= nil
    end

    local state = player:getContentState()
    return state.contentGroupId ~= 0 or state.privateAreaName ~= nil
end

-- Returns why a party member cannot be moved now, or nil when it can.
function bahamut.gmCommands.partyMoveProblem(caller, member)
    if bahamut.gmCommands.inContentOrPrivateArea(caller, member) then
        return string.format('%s is in content or a private area.', member:getName())
    end

    if member:isReadyForPositionChange() ~= true then
        return string.format('%s is not ready to move. Retry shortly.', member:getName())
    end

    return nil
end

-- Reads the effect fields from values[first..]: effect, power, duration, tier
-- and tick, each a whole number within its bound, the last four optional.
-- Returns { effectId, power, duration, tier, tick }, or nil and the refusal
-- sentence.
function bahamut.gmCommands.parseEffectFields(values, first)
    if #values - first + 1 > 5 then
        return nil, 'Too many values. An effect takes at most 5 fields: effect, power, duration, tier, and tick.'
    end

    local effectId = tonumber(values[first])
    local power = tonumber(values[first + 1]) or 0
    local duration = tonumber(values[first + 2]) or 0
    local tier = tonumber(values[first + 3]) or 0
    local tick = tonumber(values[first + 4]) or 0

    if effectId == nil or effectId < bahamut.gmCommands.STATUS_EFFECT_ID_MIN
        or effectId > bahamut.gmCommands.STATUS_EFFECT_ID_MAX or effectId ~= math.floor(effectId)
        or power < 0 or power > bahamut.utils.MAX_SAFE_INTEGER or power ~= math.floor(power)
        or duration < 0 or duration > bahamut.utils.MAX_UINT32 or duration ~= math.floor(duration)
        or tier < 0 or tier > 255 or tier ~= math.floor(tier)
        or tick < 0 or tick > bahamut.utils.MAX_UINT32 or tick ~= math.floor(tick) then
        return nil, string.format(
            'Effect fields are out of range. Effect must be %d to %d, power 0 to %d, '
            .. 'duration and tick 0 to %d, and tier 0 to 255.',
            bahamut.gmCommands.STATUS_EFFECT_ID_MIN, bahamut.gmCommands.STATUS_EFFECT_ID_MAX,
            bahamut.utils.MAX_SAFE_INTEGER, bahamut.utils.MAX_UINT32)
    end

    return { effectId = effectId, power = power, duration = duration, tier = tier, tick = tick }
end

-- Reads one status effect storage id. Returns it, or nil and the refusal sentence.
function bahamut.gmCommands.parseEffectId(text)
    local effectId = tonumber(text)
    if effectId == nil or effectId < bahamut.gmCommands.STATUS_EFFECT_ID_MIN
        or effectId > bahamut.gmCommands.STATUS_EFFECT_ID_MAX or effectId ~= math.floor(effectId) then
        return nil, string.format('Effect must be a whole number from %d to %d%s.',
            bahamut.gmCommands.STATUS_EFFECT_ID_MIN, bahamut.gmCommands.STATUS_EFFECT_ID_MAX,
            bahamut.gmCommands.got(text))
    end

    return effectId
end

-- The owned Guildleve director, else the director the instance or raid
-- catalog names for the private area, or the Lesser Ifrit route of the held
-- quest. Other content a quest script starts has no catalog row and is not
-- found.
function bahamut.gmCommands.contentDirector(player)
    local guildleve = player:getGuildleveDirector()
    if guildleve ~= nil then
        return guildleve
    end

    local privateArea = player:getPrivateArea()
    if privateArea == nil then
        return nil
    end

    for _, entry in pairs(bahamut.instance.entries) do
        if entry.contentName == privateArea.name then
            return player:getDirector(entry.directorPath)
        end
    end

    for _, definition in pairs(bahamut.instanceRaid.defs) do
        if definition.areaName == privateArea.name then
            return player:getDirector(definition.director)
        end
    end

    local heldQuest = bahamut.itKillsWithFire.getHeldQuest(player)
    local route = heldQuest and heldQuest.contentAreas and heldQuest.contentAreas.ifrit
    if route ~= nil and route.content == privateArea.name then
        return player:getDirector(route.director)
    end

    return nil
end

-- The refusal for a quest a failed !reloadquest unregistered, without a final stop.
function bahamut.gmCommands.unregisteredQuestText(questId)
    return string.format('Quest %d is not registered; fix it and run !reloadquest %d first', questId, questId)
end

-- True when the caller's private area is a raid: an instanceRaid row, or the
-- Lesser Ifrit route of the held quest.
function bahamut.gmCommands.inRaid(player, privateArea)
    for _, definition in pairs(bahamut.instanceRaid.defs) do
        if definition.areaName == privateArea.name then
            return true
        end
    end

    local heldQuest = bahamut.itKillsWithFire.getHeldQuest(player)
    local route = heldQuest and heldQuest.contentAreas and heldQuest.contentAreas.ifrit
    return route ~= nil and route.content == privateArea.name
end

-- The signals the caller's content declares for a GM, by the name the command
-- takes, or nil when it declares none. An instance names its win signal in
-- bahamut.instance.outcomes; a raid's win is the owner's own serial clear
-- signal, the one its notice event waits on.
function bahamut.gmCommands.contentSignals(player)
    local privateArea = player:getPrivateArea()
    if privateArea == nil then
        return nil
    end

    local entry = bahamut.instance.outcomes[privateArea.name]
    if entry ~= nil and entry.winSignal ~= nil then
        return { win = entry.winSignal }
    end

    for key, definition in pairs(bahamut.instanceRaid.defs) do
        if definition.areaName == privateArea.name then
            return { win = bahamut.instanceRaid.outcome(key).winSignal(player) }
        end
    end

    return nil
end

-- Ends the caller's own content run through its abort path, which runs the
-- content's onAbort and never its finish or quest-completion hooks. The abort
-- picks the caller's first unfinished area, so a party participant, who owns
-- none, and an owner standing in a later area are refused here: natively the
-- first would fail the whole dispatch and the second would end another run.
function bahamut.gmCommands.requestAbort(player, command, contentName)
    if not player:ownsContentArea() then
        bahamut.gmCommands.error(player, command, "Only the run's owner can reset it.")
        return
    end

    local zone = player:getZone()
    if zone == nil then
        bahamut.gmCommands.error(player, command, 'The caller has no active zone object.')
        return
    end

    zone:contentFailed()
    bahamut.gmCommands.info(player, command, string.format('Requested an abort of %s.', contentName))
end

-- Names an item row for success text; falls back to the bare id.
function bahamut.gmCommands.itemLabel(item)
    if type(item.name) == 'string' and item.name ~= '' then
        return string.format('%s (id %d)', item.name, item.itemId)
    end

    return string.format('item %d', item.itemId)
end

local function matchRow(rows, value)
    local key = bahamut.nameKey(value)
    for id, row in pairs(rows) do
        if row[1] == key or bahamut.nameKey(row[2]) == key then
            return id, row
        end
    end
end

-- Returns classId, jobId (0 for a class), and the matched name row.
function bahamut.gmCommands.resolveClassJob(value)
    local id = tonumber(value)
    if id ~= nil and id == math.floor(id) then
        local job = bahamut.jobName[id]
        if job ~= nil then
            return job[3], id, job
        end

        local class = bahamut.className[id]
        if class ~= nil then
            return id, 0, class
        end

        return nil
    end

    local classId, class = matchRow(bahamut.className, value)
    if classId ~= nil then
        return classId, 0, class
    end

    local jobId, job = matchRow(bahamut.jobName, value)
    if jobId ~= nil then
        return job[3], jobId, job
    end
end

local questIdMask = 0x000FFFFF

-- Resolves a quest argument (ID, registry name, or actor name) to the
-- quest's static actor and quest ID.
function bahamut.gmCommands.resolveQuest(value)
    if value == nil or value == '' then
        return nil
    end

    local numericId = tonumber(value)
    local actor
    if numericId ~= nil then
        if numericId < 1 or numericId > questIdMask or numericId ~= math.floor(numericId) then
            return nil
        end

        actor = getStaticActorById(bahamut.actorId.QUEST_MASK + numericId)
    else
        -- Registry keys hold no punctuation, so a typed title's other punctuation
        -- reads as a separator.
        local registryKey = bahamut.nameKey(string.gsub(value, "[^%w']+", ' '))
        local registryId = bahamut.quest and bahamut.quest._byName[registryKey]
        if registryId ~= nil then
            actor = getStaticActorById(bahamut.actorId.QUEST_MASK + registryId)
        else
            actor = getStaticActor(value)
        end
    end

    if actor == nil or actor.actorId == nil then
        return nil
    end

    local questId = actor.actorId - bahamut.actorId.QUEST_MASK
    if questId < 1 or questId > questIdMask or questId ~= math.floor(questId) then
        return nil
    end

    return actor, questId
end

-- Names a quest for reply text: "Sundered Skies (110005)" from the registry
-- key, or the bare id when the registry has none. Of several keys for one id,
-- the first in alphabetical order names it.
function bahamut.gmCommands.questLabel(questId)
    local byName = bahamut.quest and bahamut.quest._byName
    local bestKey
    if byName ~= nil then
        for key, id in pairs(byName) do
            if id == questId and (bestKey == nil or key < bestKey) then
                bestKey = key
            end
        end
    end

    if bestKey == nil then
        return string.format('%d', questId)
    end

    local title = string.gsub(string.lower(bestKey), '(%a)(%a*)', function(first, rest)
        return string.upper(first) .. rest
    end)
    return string.format('%s (%d)', string.gsub(title, '_', ' '), questId)
end

-- The completion bitfield covers quest ids 110001 through 112048.
local completedQuestFirstId = 110001
local completedQuestLastId = 112048

local function clearGmTutorialMarker(player, questId)
    if bahamut.instance ~= nil and
        player:getCharVar(bahamut.instance.gmTutorialQuestVar) == questId then
        player:setCharVar(bahamut.instance.gmTutorialQuestVar, 0)
    end
end

-- Returns nil when the quest reached phase, else the refusal sentence.
local function transitionToPhase(player, definition, phase)
    local result = definition:transition(player,
        {
            milestone = 'gm:questreset',
            prog = { from = 0, to = phase },
            journal = { phase = phase },
            cause = 'immediate',
        })
    if result == nil or result == 'applied' then
        return nil
    end

    return string.format('Quest %d was cleared but could not be set to phase %d (%s).',
        definition.questId, phase, tostring(result))
end

-- Clears every trace of a quest on the player: the journal entry (through the
-- abandon path, which also clears its ENpc overlays), the completion row, and
-- every CharVar under the quest prefix (Prog, Flags, Counter0..3, milestones).
-- Returns 'active', 'completed' or nil for what the quest was before.
function bahamut.gmCommands.resetQuest(player, questId)
    local was
    if player:getQuest(questId) ~= nil then
        player:abandonQuest(questId)
        was = 'active'
    elseif player:hasCompletedQuest(questId) then
        player:removeCompletedQuest(questId)
        was = 'completed'
    end

    player:clearVarsWithPrefix(Quest.getVarPrefix(questId))
    clearGmTutorialMarker(player, questId)
    return was
end

-- Resets the quest and grants it again at phase, through the same immediate
-- transition !instance uses. Returns what the quest was before (as reset
-- does) and, when it refuses, the refusal sentence.
function bahamut.gmCommands.resetQuestToPhase(player, questId, phase)
    local definition = Quest.getByQuestId(questId)
    if phase ~= 0 and definition == nil then
        return nil, string.format('Quest %d has no script, so it can only be granted at phase 0.', questId)
    end

    -- A handle abandoned in this call stays the one getQuest returns, so a
    -- transition after a same-call re-add would be dropped. Clear in place.
    if phase ~= 0 and player:getQuest(questId) ~= nil then
        definition:clearQuestData(player)
        clearGmTutorialMarker(player, questId)
        return 'active', transitionToPhase(player, definition, phase)
    end

    local was = bahamut.gmCommands.resetQuest(player, questId)
    if player:addQuest(questId, true) == false then
        return was, 'The quest journal is full. The quest was cleared and not granted again.'
    end

    if phase ~= 0 then
        return was, transitionToPhase(player, definition, phase)
    end

    return was
end

-- The raid key !raid and !raidprep share for It Kills with Fire.
bahamut.gmCommands.IFRIT_NORMAL_RAID = 'ifrit_normal'

-- Sets the player up at It Kills with Fire's raid step as if they had played to
-- it. Enlists them in their own company (else company), completes the two
-- company quests before it, and sets the six crystals and the Inferno
-- Flambeau. Returns the quest id, or nil and a refusal.
function bahamut.gmCommands.prepareIfritRaid(player, company)
    local setup = bahamut.itKillsWithFire.setup
    if player.gcCurrent ~= nil and player.gcCurrent ~= 0 then
        company = player.gcCurrent
    end

    local questId, row
    for id, candidate in pairs(setup.companies) do
        if candidate.company == company then
            questId, row = id, candidate
        end
    end

    if row == nil then
        return nil, 'no grand company'
    end

    if Quest.getByQuestId(questId) == nil then
        return nil, bahamut.gmCommands.unregisteredQuestText(questId)
    end

    local rank = player[row.rankField] or 0
    local enlisted = rank >= setup.enlistedRank and rank ~= setup.recruitRank
    if player.gcCurrent ~= company or not enlisted then
        player:setGrandCompany(company, enlisted and rank or setup.enlistedRank)
    end

    for _, beforeId in ipairs(row.before) do
        if not player:hasCompletedQuest(beforeId) then
            player:completeQuest(beforeId)
        end
    end

    for _, otherId in ipairs(setup.questIds) do
        if otherId ~= questId then
            bahamut.gmCommands.resetQuest(player, otherId)
        end
    end

    local _, refusal = bahamut.gmCommands.resetQuestToPhase(player, questId, 5)
    if refusal ~= nil then
        return nil, refusal
    end

    local quest, activeQuest = Quest.getByQuestId(questId), player:getQuest(questId)
    if activeQuest == nil or quest:getProg(player) ~= 5 then
        return nil, 'the quest did not reach the raid step'
    end

    for _, flag in ipairs(setup.crystalFlags) do
        quest:setFlag(activeQuest, flag, true)
    end

    quest:setFlag(activeQuest, 'InfernoFlambeau', true)
    bahamut.quest.refreshENpcs(activeQuest)
    return questId
end

-- Every quest the player holds or has completed: scripted quests plus the
-- whole completion bitfield range, in id order.
function bahamut.gmCommands.heldQuestIds(player)
    local seen = {}
    local ids = {}
    local function consider(questId)
        if not seen[questId] and
            (player:getQuest(questId) ~= nil or player:hasCompletedQuest(questId)) then
            seen[questId] = true
            table.insert(ids, questId)
        end
    end

    for questId in pairs(bahamut.quest._byQuestId) do
        consider(questId)
    end

    for questId = completedQuestFirstId, completedQuestLastId do
        consider(questId)
    end

    table.sort(ids)
    return ids
end

-- A nudge's arguments: a distance, default 5, and a direction word from
-- directions, default 0, in either order. Returns distance and direction, or nil
-- and the refusal text. usage names the accepted direction words.
function bahamut.gmCommands.parseMovement(arg1, arg2, directions, usage)
    local distance = 5
    local direction = 0
    if arg1 == nil then
        return distance, direction
    end

    local firstNumber = tonumber(arg1)
    local secondNumber = tonumber(arg2)
    if firstNumber ~= nil and not bahamut.utils.isFinite(firstNumber)
        or secondNumber ~= nil and not bahamut.utils.isFinite(secondNumber) then
        return nil, 'Distance must be a finite number.'
    end

    if firstNumber ~= nil then
        distance = firstNumber
        if arg2 ~= nil and secondNumber == nil then
            direction = directions[string.upper(arg2)]
        end
    elseif secondNumber ~= nil then
        distance = secondNumber
        direction = directions[string.upper(arg1)]
    end

    if (firstNumber == nil and secondNumber == nil) or direction == nil then
        return nil, string.format('Unrecognized parameters "%s". Use a distance and an optional %s.',
            table.concat({ arg1, arg2 }, ' '), usage)
    end

    return distance, direction
end
