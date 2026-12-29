-----------------------------------
-- Guildleve
-- Guildleve definitions and plate/border animation conversion.
-----------------------------------

local Content = require('globals/interaction/content')

bahamut = bahamut or {}
bahamut.guildleve = bahamut.guildleve or {}
bahamut.guildleve._byId = bahamut.guildleve._byId or {}

-- Base of the scripts under guildleves/content/. The attempt itself lives
-- natively and the owner stays in the public zone, so a run has no Lua state.
GuildleveContent = GuildleveContent or Content:extend({})

Guildleve = Guildleve or {}
Guildleve.__index = Guildleve

-- The class and variants come from the typed catalog the native runtime installs,
-- so a local definition is checked and bound only once that catalog exists.
local function validateLocalDefinition(guildleve)
    assert(guildleve.category == 'local', 'local Guildleve definition has the wrong category')
    local catalog = bahamut.guildleve._localCatalog
    if catalog == nil then
        return
    end

    local data = catalog[guildleve.guildleveId]
    assert(type(data) == 'table' and data.guildleveId == guildleve.guildleveId and
        data.category == 'local' and data.recommendedClass ~= 1 and
        type(data.variants) == 'table', 'local Guildleve catalog identity differs')
    assert(guildleve.recommendedClass == nil or guildleve.recommendedClass == data.recommendedClass,
        'local Guildleve definition differs from its catalog class')
    local count = 0
    for index, variant in pairs(data.variants) do
        assert(type(index) == 'number' and index % 1 == 0 and index >= 1 and index <= 4 and
            type(variant) == 'table' and variant.variant == index,
            'local Guildleve variant differs')
        count = count + 1
    end

    assert(count == 4, 'local Guildleve requires four variants')
    guildleve.recommendedClass = data.recommendedClass
    guildleve.catalog = data
end

-- A definition in scripts/guildleves/local.lua is a local commission; every other
-- definition is regional. A regional file may not claim a local catalog identity.
local function isLocalIdentity(guildleve)
    local catalog = bahamut.guildleve._localCatalog
    return guildleve.category == 'local' or (catalog ~= nil and catalog[guildleve.guildleveId] ~= nil)
end

function Guildleve:new(guildleveId, directorClassPath)
    assert(type(guildleveId) == 'number' and guildleveId > 0 and guildleveId % 1 == 0,
        'Guildleve:new requires a positive integer guildleve id')
    assert(bahamut.guildleve._byId[guildleveId] == nil,
        'duplicate Guildleve definition for id ' .. guildleveId)
    assert(directorClassPath == nil or type(directorClassPath) == 'string',
        'Guildleve Director class path must be a string')
    local source = bahamut._currentLoadingFile
    local isLocal = type(source) == 'string' and source:match('^scripts/guildleves/local%.lua$') ~= nil
    local guildleve = setmetatable(
        {
            guildleveId = guildleveId,
            _source = source,
            category = isLocal and 'local' or 'regional',
            directorClassPath = directorClassPath,
        }, self)
    if isLocalIdentity(guildleve) then
        assert(directorClassPath == nil, 'local Guildleve has no Director')
        validateLocalDefinition(guildleve)
    end

    bahamut.guildleve._byId[guildleveId] = guildleve
    return guildleve
end

function bahamut.guildleve.getById(guildleveId)
    return bahamut.guildleve._byId[guildleveId]
end

function bahamut.guildleve.clearFromSource(sourcePath)
    local removed = 0
    for guildleveId, guildleve in pairs(bahamut.guildleve._byId) do
        if guildleve._source == sourcePath then
            bahamut.guildleve._byId[guildleveId] = nil
            removed = removed + 1
        end
    end

    return removed
end
function bahamut.guildleve.validateLocalDefinitions(requireComplete)
    assert(type(requireComplete) == 'boolean', 'local completeness requires a boolean')
    for guildleveId, guildleve in pairs(bahamut.guildleve._byId) do
        if isLocalIdentity(guildleve) then
            assert(guildleve.guildleveId == guildleveId, 'local Guildleve registry key differs')
            validateLocalDefinition(guildleve)
        end
    end

    if requireComplete then
        local catalog = bahamut.guildleve._localCatalog
        assert(type(catalog) == 'table', 'local completeness requires its typed catalog')
        for guildleveId, data in pairs(catalog) do
            if data.recommendedClass ~= 1 then
                local definition = bahamut.guildleve._byId[guildleveId]
                assert(definition ~= nil, 'missing local Guildleve definition for id ' .. guildleveId)
                assert(type(definition.filterRecipes) == 'function',
                    'local Guildleve requires its consumed recipe filter')
            end
        end
    end

    return true
end

-- Supplied local recipes do not require inventory material matches. Native Begin owns admission.
function bahamut.guildleve.filterLocalRecipes(definition, player, attempt, candidates)
    local registry = bahamut.guildleve
    local catalog = type(attempt) == 'table' and registry._localCatalog and
        registry._localCatalog[attempt.guildleveId] or nil
    if type(definition) ~= 'table' or type(catalog) ~= 'table' or
        registry._byId[attempt.guildleveId] ~= definition or definition.category ~= 'local' or
        definition.guildleveId ~= attempt.guildleveId or definition.catalog ~= catalog or
        definition.recommendedClass ~= catalog.recommendedClass or type(catalog.variants) ~= 'table' or
        player == nil or type(player.getClass) ~= 'function' or
        type(player.getLocalGuildleveAttempt) ~= 'function' or
        (candidates ~= nil and type(candidates) ~= 'table') then
        return {}
    end

    local variant = catalog.variants[attempt.variant]
    local current = player:getLocalGuildleveAttempt(attempt.guildleveId)
    if type(variant) ~= 'table' or variant.variant ~= attempt.variant or
        type(current) ~= 'table' or attempt.reconciliationHold ~= false or
        current.reconciliationHold ~= false or current.guildleveId ~= attempt.guildleveId or
        current.slot ~= attempt.slot or current.variant ~= attempt.variant or
        type(attempt.generation) ~= 'string' or current.generation ~= attempt.generation or
        (current.state ~= 0 and current.state ~= 1) or
        type(current.attemptsRemaining) ~= 'number' or current.attemptsRemaining <= 0 or
        current.recommendedClass ~= catalog.recommendedClass or
        player:getClass() ~= catalog.recommendedClass or
        attempt.recommendedClass ~= current.recommendedClass or
        current.objectiveItemId ~= variant.objectiveItemId or
        current.objectiveQuantity ~= variant.objectiveQuantity or
        current.numberOfAttempts ~= variant.numberOfAttempts or
        attempt.objectiveItemId ~= current.objectiveItemId or
        attempt.objectiveQuantity ~= current.objectiveQuantity or
        attempt.numberOfAttempts ~= current.numberOfAttempts then
        return {}
    end

    if candidates == nil then
        local resolver = type(getRecipeResolver) == 'function' and getRecipeResolver() or nil
        if resolver == nil or type(resolver.getRecipeIdsForCrafter) ~= 'function' or
            type(resolver.getRecipeById) ~= 'function' then
            return {}
        end

        candidates = {}
        -- The objective item narrows the class catalog before the menu cap.
        local ids = resolver.getRecipeIdsForCrafter(catalog.recommendedClass, variant.objectiveItemId)
        for _, id in ipairs(ids) do
            local recipe = resolver.getRecipeById(id)
            if recipe ~= nil then candidates[#candidates + 1] = recipe end
        end
    end

    local filtered = {}
    for _, recipe in ipairs(candidates) do
        if recipe ~= nil and recipe.resultItemID == variant.objectiveItemId then
            filtered[#filtered + 1] = recipe
        end
    end

    -- CALIBRATION: a fitting recipe leaves two attempts beyond the crafts that reach the target.
    -- The whole list stands when none fits.
    local fitting = {}
    for _, recipe in ipairs(filtered) do
        local yield = tonumber(recipe.resultQuantity) or 0
        if yield > 0 and math.ceil(variant.objectiveQuantity / yield) + 2 == variant.numberOfAttempts then
            fitting[#fitting + 1] = recipe
        end
    end

    return #fitting > 0 and fitting or filtered
end

-- finished limits the claim to that run's own quote.
function bahamut.guildleve.claimPendingRegionalReward(player, finished)
    local director = player:getGuildleveDirector()
    if director ~= nil and not director.isCompleted then
        return false
    end

    local rewards = player:getPendingGuildleveRewards()
    if type(rewards) ~= 'table' then
        return false
    end

    for _, reward in ipairs(rewards) do
        local wanted = finished == nil or
            (reward.guildleveId == finished.guildleveId and reward.attemptCount == finished.attemptCount)
        if wanted and player:claimGuildleveReward(reward.guildleveId, reward.attemptCount) == true then
            bahamut.guildleve.showRegionalReward(player, reward, 'eventGLReward')
            return true
        end
    end

    return false
end

-- Signals a content run raises for its field Director to wait on.
bahamut.guildleve.completeSignal = 'battleComplete'
bahamut.guildleve.timeoutSignal = 'guildleveTimeout'

-- Seats the owner and the area Director as members of the area Director.
function bahamut.guildleve.seatOwner(player, director)
    player:addDirector(director)
    director:addMember(player)
    director:addMember(director)
end

-- Abandons a run past its time limit and raises the timeout signal; true when it did.
function bahamut.guildleve.timeoutIfExpired(player, guildleve)
    local data = getGuildleveData(guildleve.guildleveId)
    if player:getServerTime() - guildleve.startTime >= data.timeLimit * 60 then
        guildleve:abandonGuildleve()
        sendSignal(bahamut.guildleve.timeoutSignal)
        return true
    end

    return false
end

-- An examined point queues its use on the run that spawned it. The run's next update applies it.
-- True when the actor is such a point.
function bahamut.guildleve.handlePointEvent(player, npc)
    local run = Content.actorRun(npc.actorId)
    local index = run ~= nil and run.pointActors ~= nil and run.pointActors[npc.actorId] or nil
    if index == nil then
        return false
    end

    run.pointRequests[#run.pointRequests + 1] = index
    return true
end

-- The content command queues its target on the user's newest battle run. True when one took it.
function bahamut.guildleve.handleContentCommand(player, targetActorId)
    local byOwner = bahamut.content.newest.GuildleveBattlecraft
    local runId = byOwner ~= nil and byOwner[player.actorId] or nil
    local run = runId ~= nil and bahamut.content.runs[runId] or nil
    if run == nil or run.commandRequests == nil or targetActorId == nil then
        return false
    end

    run.commandRequests[#run.commandRequests + 1] = targetActorId
    return true
end

-- A regional Guildleve runs in the zone the player stands in; its enemies are
-- dynamic actors of that zone, with no separate area or zone change.
function bahamut.guildleve.startInPlace(player, thisDirector)
    thisDirector:startGuildleve()
    thisDirector:syncAllInfo()
    -- The second operand of 50022 is the star count, which the client sheet prints.
    attentionMessage(player, bahamut.gameMessage.LEVE_ACTIVATED, thisDirector.guildleveId,
        thisDirector.selectedDifficulty + 1)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.LEVE_TIME_REMAINING, bahamut.messageType.SYSTEM,
        getGuildleveData(thisDirector.guildleveId).timeLimit)
    local area = player:getZone():createGuildleveContentArea(player, thisDirector)
    assert(area ~= nil, 'Guildleve field creation failed')
    local areaDirector = area:getContentDirector()
    assert(areaDirector ~= nil, 'Guildleve field has no Director')
    -- No zone-in carries the Director to the client, so it spawns now, ahead of the kick
    -- below that names it.
    areaDirector:startDirector(true)
    -- False: true stages a Notice target that nothing clears while this event stays open,
    -- and the client refuses commands while it is set.
    player:kickEvent(areaDirector, 'noticeEvent', false)
end

-- Slots: guildleve, clear time in elapsed seconds, completion gil, difficulty bonus gil,
-- faction, faction bonus gil, credits, two item slots and the stars, 1 to 5. The levequest
-- gil fills the first item slot as the gil item. EXP is granted by the native claim transaction.
-- xivl-client-scripts:docs/reward-widget-result-contracts.md, "Retained received value".
-- The name must exist on the event owner's class: eventGLReward on an aetheryte.
function bahamut.guildleve.showRegionalReward(player, reward, functionName)
    callClientFunction(player, functionName or 'eventGuildleveReward', reward.guildleveId, reward.elapsedSeconds or 0,
        reward.completionGil or 0, reward.difficultyBonusGil or 0, reward.factionId or 0,
        reward.factionBonusGil or 0, reward.factionCredit or 0, reward.rewardItem1 or 0,
        reward.rewardQuantity1 or 0, reward.rewardItem2 or 0, reward.rewardQuantity2 or 0,
        (reward.difficulty or 0) + 1)
end

-- Payload slots follow xivl-client-scripts:docs/aetheryte-guildleve-events.md.
-- The client only displays them. A faction leve fills the faction, the player's
-- standing with it and the credit reward. The Favor balance and the guild-mark
-- class have no persisted owner, so they send zero.
-- Leve link is offered to a party member who joined the run holding the same
-- accepted Guildleve. A zero Favor cost hides Guardian's Aspect.
local playMenuSlots =
{
    'guildleveId',
    'canLeveLink',
    'factionId',
    'areaFactionStanding',
    'factionCreditReward',
    'currentGuardianFavor',
    'guardianAspectFavorCost',
    'currentDifficulty',
    'guildMarkClassId',
}

-- The gil item that carries the levequest gil in a reward slot.
local GIL_ITEM_ID = 1000001

-- Message 50081 reports the star level a run was lowered to.
local DIFFICULTY_LOWERED_MESSAGE = 50081

-- Only the owner of a combat run lowers its difficulty. Fieldcraft runs bind
-- each gathering source to the difficulty chosen at the start, and a faction
-- leve has one fixed difficulty.
local function canLowerDifficulty(director)
    local definition = bahamut.guildleve.getById(director.guildleveId)
    local data = type(getGuildleveData) == 'function' and getGuildleveData(director.guildleveId) or nil
    return director.isPartyParticipant ~= true and definition ~= nil and definition.contentScript ~= nil and
        definition.contentScript ~= 'content/Fieldcraft' and (data == nil or data.fixedDifficulty ~= true)
end

-- The faction slots of a leve's data: faction, the player's standing with it and the
-- credits a claim would pay this player. The reward is zero once the player has claimed
-- the leve before. Leves with no faction send zero. Calls without a player send zero standing.
local function factionSlots(data, player)
    if data == nil or (data.factionId or 0) == 0 then
        return 0, 0, 0
    end

    local standing = 0
    local reward = data.factionCreditReward or 0
    if player ~= nil then
        if player.getFactionCredits ~= nil then
            standing = player:getFactionCredits(data.factionId) or 0
        end

        if reward > 0 and player.hasClaimedGuildleve ~= nil and player:hasClaimedGuildleve(data.guildleveId) ~= false then
            reward = 0
        end
    end

    return data.factionId, standing, reward
end

-- The player is optional: without it the standing slot sends zero.
function bahamut.guildleve.playMenuPayload(director, player)
    local lowerable = canLowerDifficulty(director)
    local data = type(getGuildleveData) == 'function' and getGuildleveData(director.guildleveId) or nil
    local factionId, standing, creditReward = factionSlots(data, player)
    return
    {
        guildleveId = director.guildleveId,
        canLeveLink = player ~= nil and player.linkLeaderGuildleve ~= nil and player:linkLeaderGuildleve(true) == true,
        factionId = factionId,
        areaFactionStanding = standing,
        factionCreditReward = creditReward,
        currentGuardianFavor = 0,
        guardianAspectFavorCost = 0,
        -- A zero difficulty hides the menu's lower-difficulty choice.
        currentDifficulty = lowerable and director.selectedDifficulty + 1 or 0,
        guildMarkClassId = 0,
    }
end

-- Returns the aetheryte menu choice for the player's active Guildleve.
function bahamut.guildleve.callPlayMenu(player, director)
    local payload = bahamut.guildleve.playMenuPayload(director, player)
    local args = {}
    for index, slot in ipairs(playMenuSlots) do
        args[index] = payload[slot]
    end

    return callClientFunction(player, 'eventGLPlay', unpack(args, 1, #playMenuSlots))
end

-- Steps the owner's run down to a lower star level from 1 to 5. True when it did.
function bahamut.guildleve.lowerDifficulty(player, director, difficulty)
    if type(difficulty) ~= 'number' or difficulty % 1 ~= 0 or difficulty < 1 or difficulty > 5 or
        not canLowerDifficulty(director) or difficulty - 1 >= director.selectedDifficulty then
        return false
    end

    director:lowerGuildleveDifficulty(difficulty - 1)
    player:sendGameMessage(getWorldMaster(), DIFFICULTY_LOWERED_MESSAGE, bahamut.messageType.SYSTEM, difficulty)
    return true
end

-- Runs the active-Guildleve aetheryte menu. Choice 2 links the member's own attempt,
-- 4 lowers the difficulty and 6 abandons the run. The link announces itself natively.
function bahamut.guildleve.handleActiveMenu(player, director)
    -- Paying a finished run here closes it, as the warp point does. Unpaid, it stays open.
    if director.isCompleted and bahamut.guildleve.claimPendingRegionalReward(player, director) then
        if director.isPartyParticipant ~= true then
            player:getZone():contentFinished()
        end

        director:endDirector()
        return
    end

    local choice, difficulty = bahamut.guildleve.callPlayMenu(player, director)

    if choice == 2 then
        if player.linkLeaderGuildleve == nil or player:linkLeaderGuildleve() ~= true then
            player:sendMessage(bahamut.messageType.SYSTEM, '', 'Leve link failed.')
        end
    elseif choice == 4 then
        bahamut.guildleve.lowerDifficulty(player, director, difficulty)
    elseif choice == 6 then
        director:abandonGuildleve()
        -- The run's enemies are public actors of this zone; finishing the area despawns them.
        if director.isPartyParticipant ~= true then
            player:getZone():contentFinished()
        end

        director:endDirector()
    end
end

-- The Director path under /Director/, or nil when the definition has none.
local function directorPath(definition)
    local path = definition ~= nil and type(definition.directorClassPath) == 'string'
        and definition.directorClassPath:match('^/Director/(Guildleve/.+)$') or nil
    if path ~= nil and path:find('..', 1, true) ~= nil then
        return nil
    end

    return path
end

-- Packs the sheet plate and border icon ids into the leve start animation.
local function startAnimationFromSheet(plateIconId, borderIconId, isBoost)
    local plateBits = bit.lshift(plateIconId - 20020, 7)
    local borderBits = borderIconId - 20000
    local boostBits = isBoost and 0x8000 or 0x0
    return bit.bor(0x0B000000, boostBits, plateBits, borderBits)
end

-- Creates and starts the Director of an accepted attempt; the camp and the GM
-- start share it. Native creation validates the accepted row and the zone.
local function startAccepted(player, glId, difficulty)
    local worldMaster = getWorldMaster()
    local data = getGuildleveData(glId)
    if data ~= nil and data.heldBack == true then
        player:sendMessage(bahamut.messageType.SYSTEM, '', 'This guildleve is held back and cannot be started.')
        return false
    end

    local director = player:getZone():createGuildleveDirector(glId, difficulty - 1, player,
        directorPath(bahamut.guildleve.getById(glId)))
    player:addDirector(director)
    director:startDirector(true, glId)
    -- Native creation validates the accepted attempt and canonical path before presentation.
    player:sendGameMessage(worldMaster, bahamut.gameMessage.LEVE_STARTED, bahamut.messageType.SYSTEM, glId, player)
    player:playAnimation(startAnimationFromSheet(data.plateId, data.borderId, true))
end

bahamut.guildleve.startAccepted = startAccepted

-- A party member who can join the leader's running leve is asked first. Declining
-- opens the ordinary leve list.
function bahamut.guildleve.selectAtCamp(player)
    if player.joinLeaderGuildleve and player:joinLeaderGuildleve(true) == true then
        local join = callClientFunction(player, 'eventGLJoin')
        -- Only an affirmative reply joins; any other value declines.
        if join == true or join == 1 then
            if player:joinLeaderGuildleve() == true then
                return
            end

            player:sendMessage(bahamut.messageType.SYSTEM, '', "Unable to join the party leader's levequest.")
            return
        end
    end

    local worldMaster = getWorldMaster()
    ::SELECT_LOOP::
    local unknown, glId = callClientFunction(player, 'eventGLSelect', 0x0)
    if glId == nil or glId == 0 then
        return
    end

    ::SELECT_DETAIL::
    local data = getGuildleveData(glId)
    local definition = bahamut.guildleve.getById(glId)
    if data == nil or directorPath(definition) == nil then
        player:sendMessage(bahamut.messageType.SYSTEM, '', 'Guildleve entry data is unavailable.')
        return
    end

    if data.heldBack == true then
        player:sendMessage(bahamut.messageType.SYSTEM, '', 'This guildleve is held back and cannot be started.')
        return
    end

    -- A registered identity without a content script has nothing to spawn; starting it
    -- would leave the player in an empty run that never reaches its aims.
    if definition.contentScript == nil then
        player:sendMessage(bahamut.messageType.SYSTEM, '', 'This guildleve is not yet available.')
        return
    end

    -- The two reward slots show the levequest gil as the gil item, then the first offer item.
    local item2, quantity2 = data.rewardItem1 or 0, data.rewardQuantity1 or 0
    local completed = player.hasClaimedGuildleve ~= nil and player:hasClaimedGuildleve(glId) == true
    local unknown, begin = callClientFunction(player, 'eventGLSelectDetail', glId,
        (factionSlots(data, player)), GIL_ITEM_ID, data.levequestGil or 0, item2, quantity2, data.favorCount or 0, true,
        completed)
    if not begin then
        goto SELECT_LOOP
    end

    ::SELECT_DIFFICULTY::
    -- A faction leve offers no star choice and always runs at one star.
    local difficulty = 1
    if data.fixedDifficulty ~= true then
        player:sendGameMessage(worldMaster, bahamut.gameMessage.SELECT_DIFFICULTY, bahamut.messageType.SYSTEM)
        difficulty = callClientFunction(player, 'eventGLDifficulty', glId)
        if difficulty == nil then
            goto SELECT_DETAIL
        end
    end

    if type(difficulty) ~= 'number' or difficulty % 1 ~= 0 or difficulty < 1 or difficulty > 5 then
        return
    end

    -- Slots: guildleveId, difficulty, factionId, areaFactionStanding,
    -- factionCreditRewardEstimate, then four warning flags. A leve without a
    -- faction sends zeros, which shows no faction block.
    local factionId, standing, creditReward = factionSlots(data, player)
    local confirm = callClientFunction(player, 'eventGLStart', glId, difficulty,
        factionId, standing, creditReward, 0, 0, 0, 0)
    if confirm == nil then
        if data.fixedDifficulty == true then
            goto SELECT_DETAIL
        end

        goto SELECT_DIFFICULTY
    end

    -- Begin returns the offered UI difficulty and Back returns nil
    -- (xivl-client-scripts:docs/aetheryte-guildleve-events.md).
    if confirm ~= difficulty then
        return
    end

    startAccepted(player, glId, difficulty)
end
