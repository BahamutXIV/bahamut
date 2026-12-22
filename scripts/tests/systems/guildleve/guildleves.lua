-----------------------------------
-- Spec: Guildleve Global Helpers
-----------------------------------

dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')

-- A typed local catalog row as the native runtime installs it.
local function localCatalogRow(id, class)
    local row = { guildleveId = id, category = 'local', recommendedClass = class, variants = {} }
    for index = 1, 4 do
        row.variants[index] = { variant = index, objectiveItemId = 10008203, objectiveQuantity = index }
    end

    return row
end

describe('Guildleve global helpers', function()
    local originalRegistry
    local originalFactory
    local originalSource
    local originalResolver

    before_each(function()
        originalRegistry = bahamut.guildleve
        originalFactory = rawget(_G, 'Guildleve')
        originalSource = bahamut._currentLoadingFile
        originalResolver = getRecipeResolver
        -- The plain Lua runner does not install the native catalog; seed two typed rows.
        bahamut.guildleve =
        {
            _localCatalog = { [120005] = localCatalogRow(120005, 30), [120007] = localCatalogRow(120007, 29) },
        }
        bahamut._currentLoadingFile = nil
        _G.Guildleve = nil
        dofile('scripts/globals/guildleve.lua')
    end)

    after_each(function()
        bahamut.guildleve = originalRegistry
        bahamut._currentLoadingFile = originalSource
        _G.Guildleve = originalFactory
        _G.getRecipeResolver = originalResolver
    end)

    it('asks with eventGLJoin and joins the leader run before presenting another leve', function()
        local originalCall = rawget(_G, 'callClientFunction')
        local checks, joins, asked = 0, 0, 0
        _G.callClientFunction = function(_, name)
            assert(name == 'eventGLJoin', 'an accepted join must not open the leve list')
            asked = asked + 1
            return 1
        end
        local ok, err = pcall(bahamut.guildleve.selectAtCamp,
            {
                joinLeaderGuildleve = function(_, checkOnly)
                    if checkOnly == true then
                        checks = checks + 1
                    else
                        joins = joins + 1
                    end

                    return true
                end,
            })
        _G.callClientFunction = originalCall
        assert(ok, err)
        assert(checks == 1 and asked == 1 and joins == 1)
    end)

    it('opens the leve list when the member declines the join prompt', function()
        local originalCall = rawget(_G, 'callClientFunction')
        local originalWorld = rawget(_G, 'getWorldMaster')
        _G.getWorldMaster = function() return {} end
        local ok, err = pcall(function()
            for _, reply in ipairs({ false, 0, 2, -3 }) do
                local calls, joins = {}, 0
                _G.callClientFunction = function(_, name)
                    calls[#calls + 1] = name
                    if name == 'eventGLJoin' then return reply end

                    return nil, nil
                end
                bahamut.guildleve.selectAtCamp(
                    {
                        joinLeaderGuildleve = function(_, checkOnly)
                            if checkOnly ~= true then joins = joins + 1 end

                            return true
                        end,
                    })
                assert(joins == 0 and table.concat(calls, ',') == 'eventGLJoin,eventGLSelect', tostring(reply))
            end
        end)
        _G.callClientFunction = originalCall
        _G.getWorldMaster = originalWorld
        assert(ok, err)
    end)

    it('retains the solo camp selection when party admission is refused', function()
        local originalCall = rawget(_G, 'callClientFunction')
        local originalWorld = rawget(_G, 'getWorldMaster')
        local requests = 0
        _G.getWorldMaster = function() return {} end
        _G.callClientFunction = function(player, name, selector)
            assert(name == 'eventGLSelect' and selector == 0)
            requests = requests + 1
            return nil, nil
        end
        local ok, err = pcall(bahamut.guildleve.selectAtCamp,
            {
                joinLeaderGuildleve = function() return false end,
            })
        _G.callClientFunction = originalCall
        _G.getWorldMaster = originalWorld
        assert(ok, err)
        assert(requests == 1)
    end)

    it('sends the aetheryte play menu payload in client slot order', function()
        local originalCall = rawget(_G, 'callClientFunction')
        local sent
        bahamut.guildleve._byId[12401] = { contentScript = 'content/Battlecraft' }
        _G.callClientFunction = function(player, functionName, ...)
            sent = { functionName = functionName, count = select('#', ...), args = { ... } }
            return 6
        end
        local ok, err = pcall(function()
            local choice = bahamut.guildleve.callPlayMenu({}, { guildleveId = 12401, selectedDifficulty = 3 })
            assert(choice == 6 and sent.functionName == 'eventGLPlay' and sent.count == 9)
            local args = sent.args
            -- Leve link is withheld, and the slots with no owner send zero and hide Guardian's Aspect.
            assert(args[1] == 12401 and args[2] == false and args[3] == 0 and args[4] == 0 and args[5] == 0)
            assert(args[6] == 0 and args[7] == 0 and args[8] == 4 and args[9] == 0)
        end)
        _G.callClientFunction = originalCall
        assert(ok, err)
    end)

    it('fills the faction play menu slots from the leve data and the player standing', function()
        local original = rawget(_G, 'getGuildleveData')
        bahamut.guildleve._byId[12401] = { contentScript = 'content/Battlecraft' }
        _G.getGuildleveData = function() return { factionId = 2, factionCreditReward = 10 } end
        local asked
        local player =
        {
            getFactionCredits = function(_, faction)
                asked = faction
                return 345
            end,
        }
        local ok, err = pcall(function()
            local play = bahamut.guildleve.playMenuPayload({ guildleveId = 12401, selectedDifficulty = 0 }, player)
            assert(play.factionId == 2 and play.areaFactionStanding == 345 and play.factionCreditReward == 10)
            assert(asked == 2)
            local bare = bahamut.guildleve.playMenuPayload({ guildleveId = 12401, selectedDifficulty = 0 })
            assert(bare.factionId == 2 and bare.areaFactionStanding == 0 and bare.factionCreditReward == 10)
        end)
        _G.getGuildleveData = original
        assert(ok, err)
    end)

    it('shows no credit reward once the player has claimed the leve', function()
        local original = rawget(_G, 'getGuildleveData')
        bahamut.guildleve._byId[12401] = { contentScript = 'content/Battlecraft' }
        _G.getGuildleveData = function() return { guildleveId = 12401, factionId = 2, factionCreditReward = 10 } end
        local asked
        local function playerClaimed(claimed)
            return
            {
                getFactionCredits = function() return 5 end,
                hasClaimedGuildleve = function(_, id)
                    asked = id
                    return claimed
                end,
            }
        end
        local ok, err = pcall(function()
            local director = { guildleveId = 12401, selectedDifficulty = 0 }
            assert(bahamut.guildleve.playMenuPayload(director, playerClaimed(true)).factionCreditReward == 0)
            assert(asked == 12401)
            assert(bahamut.guildleve.playMenuPayload(director, playerClaimed(false)).factionCreditReward == 10)
            assert(bahamut.guildleve.playMenuPayload(director, playerClaimed(nil)).factionCreditReward == 0)
        end)
        _G.getGuildleveData = original
        assert(ok, err)
    end)

    it('presents the play menu difficulty as one to five stars', function()
        bahamut.guildleve._byId[12401] = { contentScript = 'content/Battlecraft' }
        for _, nativeDifficulty in ipairs({ 0, 4 }) do
            local play = bahamut.guildleve.playMenuPayload({ guildleveId = 12401, selectedDifficulty = nativeDifficulty })
            assert(play.currentDifficulty == nativeDifficulty + 1)
        end
    end)

    it('hides the difficulty choice from a participant and from fieldcraft or contentless runs', function()
        bahamut.guildleve._byId[12401] = { contentScript = 'content/Battlecraft' }
        bahamut.guildleve._byId[3200] = { contentScript = 'content/Fieldcraft' }
        bahamut.guildleve._byId[12487] = {}
        for _, director in ipairs(
            {
                { guildleveId = 12401, selectedDifficulty = 3, isPartyParticipant = true },
                { guildleveId = 3200,  selectedDifficulty = 3 },
                { guildleveId = 12487, selectedDifficulty = 3 },
                { guildleveId = 99999, selectedDifficulty = 3 },
            }) do
            assert(bahamut.guildleve.playMenuPayload(director).currentDifficulty == 0)
        end
    end)

    it('hides the difficulty choice of a fixed-difficulty faction leve', function()
        local original = rawget(_G, 'getGuildleveData')
        bahamut.guildleve._byId[1001] = { contentScript = 'content/Battlecraft' }
        _G.getGuildleveData = function(id) return { guildleveId = id, fixedDifficulty = true } end
        local ok, err = pcall(function()
            local director = { guildleveId = 1001, selectedDifficulty = 0 }
            assert(bahamut.guildleve.playMenuPayload(director).currentDifficulty == 0)
            assert(bahamut.guildleve.lowerDifficulty({}, director, 1) == false)
        end)
        _G.getGuildleveData = original
        assert(ok, err)
    end)

    it('lowers the owner run to the chosen star level and reports it', function()
        local originalCall = rawget(_G, 'callClientFunction')
        local originalWorld = rawget(_G, 'getWorldMaster')
        bahamut.guildleve._byId[12401] = { contentScript = 'content/Battlecraft' }
        _G.getWorldMaster = function() return 'world' end
        local ok, err = pcall(function()
            for _, case in ipairs(
                {
                    { reply = { 4, 2 },  lowered = 1 },
                    { reply = { 4, 3 },  lowered = 2 },
                    { reply = { 4, 4 } },
                    { reply = { 4, 5 } },
                    { reply = { 4, 0 } },
                    { reply = { 4, 2.5 } },
                    { reply = { 4, 6 } },
                    { reply = { 4 } },
                    { reply = { 1 } },
                    { reply = { 4, 2 },  participant = true },
                }) do
                _G.callClientFunction = function() return unpack(case.reply) end
                local lowered, message
                local director =
                {
                    guildleveId = 12401,
                    selectedDifficulty = 3,
                    isPartyParticipant = case.participant,
                    lowerGuildleveDifficulty = function(_self, native) lowered = native end,
                }
                local player =
                {
                    sendGameMessage = function(_self, sender, textId, channel, stars)
                        message = { sender, textId, channel, stars }
                    end,
                }
                bahamut.guildleve.handleActiveMenu(player, director)
                assert(lowered == case.lowered)
                if case.lowered ~= nil then
                    assert(message[1] == 'world' and message[2] == 50081 and message[3] == bahamut.messageType.SYSTEM and
                        message[4] == case.lowered + 1)
                else
                    assert(message == nil)
                end
            end
        end)
        _G.callClientFunction = originalCall
        _G.getWorldMaster = originalWorld
        assert(ok, err)
    end)

    it('abandons the run on choice 6 without lowering the difficulty', function()
        local originalCall = rawget(_G, 'callClientFunction')
        bahamut.guildleve._byId[12401] = { contentScript = 'content/Battlecraft' }
        _G.callClientFunction = function() return 6 end
        local calls = {}
        local director =
        {
            guildleveId = 12401,
            selectedDifficulty = 3,
            abandonGuildleve = function() calls[#calls + 1] = 'abandon' end,
            endDirector = function() calls[#calls + 1] = 'end' end,
            lowerGuildleveDifficulty = function() calls[#calls + 1] = 'lower' end,
        }
        local player = { getZone = function() return { contentFinished = function() calls[#calls + 1] = 'area' end } end }
        local ok, err = pcall(bahamut.guildleve.handleActiveMenu, player, director)
        _G.callClientFunction = originalCall
        assert(ok, err)
        assert(table.concat(calls, ',') == 'abandon,area,end')
    end)

    it('offers leve link only when the member can link and links on choice 2', function()
        local originalCall = rawget(_G, 'callClientFunction')
        bahamut.guildleve._byId[12401] = { contentScript = 'content/Battlecraft' }
        local ok, err = pcall(function()
            for _, case in ipairs(
                {
                    { canLink = true,  choice = 2, linked = true },
                    { canLink = false, choice = 2, linked = false },
                    { canLink = true,  choice = 1 },
                }) do
                local sent, calls, failed = nil, {}, nil
                _G.callClientFunction = function(_player, name, ...)
                    sent = { name = name, args = { ... } }
                    return case.choice
                end
                local director = { guildleveId = 12401, selectedDifficulty = 2, isPartyParticipant = true }
                local player =
                {
                    linkLeaderGuildleve = function(_self, checkOnly)
                        calls[#calls + 1] = checkOnly == true and 'check' or 'link'
                        return case.canLink
                    end,
                    sendMessage = function(_self, _channel, _sender, text) failed = text end,
                }
                bahamut.guildleve.handleActiveMenu(player, director)
                assert(sent.name == 'eventGLPlay' and sent.args[1] == 12401)
                -- The client reads slot 2 as a Boolean prefix flag. Only true shows the choice.
                assert(sent.args[2] == case.canLink)
                if case.choice == 2 then
                    assert(table.concat(calls, ',') == 'check,link')
                    assert((failed == nil) == case.linked)
                else
                    assert(table.concat(calls, ',') == 'check' and failed == nil)
                end
            end

            -- Without a player the payload still sends Boolean false.
            assert(bahamut.guildleve.playMenuPayload({ guildleveId = 12401, selectedDifficulty = 0 }).canLeveLink == false)
        end)
        _G.callClientFunction = originalCall
        assert(ok, err)
    end)

    it('refuses invalid UI difficulties and mismatched start replies', function()
        local originalCall = rawget(_G, 'callClientFunction')
        local originalWorld = rawget(_G, 'getWorldMaster')
        local originalData = rawget(_G, 'getGuildleveData')
        bahamut.guildleve._byId[12487] = { directorClassPath = '/Director/Guildleve/PrivateGLBattleOrbNormal', contentScript = 'content/Battlecraft' }
        _G.getWorldMaster = function() return {} end
        _G.getGuildleveData = function() return { favorCount = 10 } end
        local ok, err = pcall(function()
            for _, reply in ipairs(
                {
                    { difficulty = 0 },
                    { difficulty = 6 },
                    { difficulty = 1, confirm = true },
                    { difficulty = 2, confirm = 1 },
                }) do
                _G.callClientFunction = function(player, name)
                    if name == 'eventGLSelect' then return 0, 12487 end

                    if name == 'eventGLSelectDetail' then return true, true end

                    if name == 'eventGLDifficulty' then return reply.difficulty end

                    assert(name == 'eventGLStart' and reply.difficulty >= 1 and reply.difficulty <= 5)
                    return reply.confirm
                end
                bahamut.guildleve.selectAtCamp(
                    {
                        sendGameMessage = function() end,
                        getZone = function() error('invalid selection must not create a Director') end,
                    })
            end
        end)
        _G.callClientFunction = originalCall
        _G.getWorldMaster = originalWorld
        _G.getGuildleveData = originalData
        assert(ok, err)
    end)

    it('starts a fixed-difficulty faction leve at one star without the star dialog', function()
        local originalCall = rawget(_G, 'callClientFunction')
        local originalWorld = rawget(_G, 'getWorldMaster')
        local originalData = rawget(_G, 'getGuildleveData')
        bahamut.guildleve._byId[1001] = { directorClassPath = '/Director/Guildleve/PrivateGLBattleOrbNormal', contentScript = 'content/Battlecraft' }
        _G.getWorldMaster = function() return {} end
        _G.getGuildleveData = function() return { favorCount = 10, fixedDifficulty = true } end
        local calls, started = {}, nil
        local ok, err = pcall(function()
            _G.callClientFunction = function(_, name, ...)
                calls[#calls + 1] = name
                if name == 'eventGLSelect' then return 0, 1001 end

                if name == 'eventGLSelectDetail' then return true, true end

                assert(name == 'eventGLStart', 'a fixed leve must not ask for a star level')
                started = select(2, ...)
                -- A reply that differs from the offered stars ends the selection.
                return 0
            end
            bahamut.guildleve.selectAtCamp({ sendGameMessage = function() end })
        end)
        _G.callClientFunction = originalCall
        _G.getWorldMaster = originalWorld
        _G.getGuildleveData = originalData
        assert(ok, err)
        assert(started == 1 and table.concat(calls, ',') == 'eventGLSelect,eventGLSelectDetail,eventGLStart')
    end)

    it('sends an empty faction block when offering a leve without a faction', function()
        local originalCall = rawget(_G, 'callClientFunction')
        local originalWorld = rawget(_G, 'getWorldMaster')
        local originalData = rawget(_G, 'getGuildleveData')
        bahamut.guildleve._byId[1001] = { directorClassPath = '/Director/Guildleve/PrivateGLBattleOrbNormal', contentScript = 'content/Battlecraft' }
        _G.getWorldMaster = function() return {} end
        _G.getGuildleveData = function() return { favorCount = 10, fixedDifficulty = true } end
        local block
        local ok, err = pcall(function()
            _G.callClientFunction = function(_, name, ...)
                if name == 'eventGLSelect' then return 0, 1001 end

                if name == 'eventGLSelectDetail' then return true, true end

                block = { select(3, ...) }
                return 0
            end
            bahamut.guildleve.selectAtCamp({ sendGameMessage = function() end })
        end)
        _G.callClientFunction = originalCall
        _G.getWorldMaster = originalWorld
        _G.getGuildleveData = originalData
        assert(ok, err)
        assert(block[1] == 0 and block[2] == 0 and block[3] == 0)
    end)

    it('refuses a registered identity that has no content script before presenting it', function()
        local originalCall = rawget(_G, 'callClientFunction')
        local originalWorld = rawget(_G, 'getWorldMaster')
        local originalData = rawget(_G, 'getGuildleveData')
        bahamut.guildleve._byId[12487] = { directorClassPath = '/Director/Guildleve/PrivateGLBattleOrbNormal' }
        _G.getWorldMaster = function() return {} end
        _G.getGuildleveData = function() return { favorCount = 10 } end
        local messages = 0
        local ok, err = pcall(function()
            _G.callClientFunction = function(player, name)
                if name == 'eventGLSelect' then return 0, 12487 end

                error('an identity without content must not reach ' .. tostring(name))
            end
            bahamut.guildleve.selectAtCamp(
                {
                    sendMessage = function() messages = messages + 1 end,
                    getZone = function() error('an identity without content must not create a Director') end,
                })
        end)
        _G.callClientFunction = originalCall
        _G.getWorldMaster = originalWorld
        _G.getGuildleveData = originalData
        assert(ok, err)
        assert(messages == 1)
    end)

    it('refuses a held back leve before presenting it and when started directly', function()
        local originalCall = rawget(_G, 'callClientFunction')
        local originalWorld = rawget(_G, 'getWorldMaster')
        local originalData = rawget(_G, 'getGuildleveData')
        bahamut.guildleve._byId[12488] = { directorClassPath = '/Director/Guildleve/PrivateGLBattleOrbNormal', contentScript = 'content/Battlecraft' }
        _G.getWorldMaster = function() return {} end
        _G.getGuildleveData = function() return { favorCount = 10, heldBack = true, plateId = 20020, borderId = 20000 } end
        local messages = 0
        local ok, err = pcall(function()
            _G.callClientFunction = function(_, name)
                if name == 'eventGLSelect' then return 0, 12488 end

                error('a held back leve must not reach ' .. tostring(name))
            end
            local player =
            {
                sendMessage = function() messages = messages + 1 end,
                getZone = function() error('a held back leve must not create a Director') end,
            }
            bahamut.guildleve.selectAtCamp(player)
            assert(bahamut.guildleve.startAccepted(player, 12488, 1) == false)
        end)
        _G.callClientFunction = originalCall
        _G.getWorldMaster = originalWorld
        _G.getGuildleveData = originalData
        assert(ok, err)
        assert(messages == 2)
    end)

    it('registers and clears one Guildleve definition by source', function()
        bahamut._currentLoadingFile = 'scripts/guildleves/Test.lua'
        local guildleve = Guildleve:new(99999, '/Director/Guildleve/Test')
        bahamut._currentLoadingFile = nil

        assert(bahamut.guildleve.getById(99999) == guildleve)
        assert(guildleve.category == 'regional' and guildleve.directorClassPath == '/Director/Guildleve/Test')
        assert(guildleve.recommendedClass == nil)
        assert(bahamut.guildleve.clearFromSource('scripts/guildleves/Test.lua') == 1)
        assert(bahamut.guildleve.getById(99999) == nil)
    end)

    it('binds local class and catalog independently of registration order', function()
        local registry = bahamut.guildleve
        local source = 'scripts/guildleves/local.lua'
        assert(not pcall(function() registry.validateLocalDefinitions(true) end),
            'complete validation requires every non-inert catalog row to have a definition')
        for _, ids in ipairs({ { 120005, 120007 }, { 120007, 120005 } }) do
            for _, id in ipairs(ids) do
                bahamut._currentLoadingFile = source
                local definition = Guildleve:new(id)
                assert(definition.category == 'local' and definition._source == source)
                assert(definition.recommendedClass == registry._localCatalog[id].recommendedClass)
                assert(definition.catalog == registry._localCatalog[id])
                definition.filterRecipes = registry.filterLocalRecipes
            end

            bahamut._currentLoadingFile = nil
            assert(registry.validateLocalDefinitions(false))
            assert(registry.validateLocalDefinitions(true))
            assert(registry.clearFromSource(source) == #ids, 'one reload clears every definition of the table')
        end
    end)

    it('binds the class when the catalog is installed after the definition loads', function()
        local registry = bahamut.guildleve
        local catalog = registry._localCatalog
        registry._localCatalog = nil
        bahamut._currentLoadingFile = 'scripts/guildleves/local.lua'
        local definition = Guildleve:new(120005)
        bahamut._currentLoadingFile = nil
        assert(definition.category == 'local' and definition.recommendedClass == nil)
        assert(registry.validateLocalDefinitions(false), 'without a catalog nothing is checked yet')
        registry._localCatalog = catalog
        assert(registry.validateLocalDefinitions(false))
        assert(definition.recommendedClass == 30 and definition.catalog == catalog[120005])
    end)

    it('filters existing local recipe candidates against the fresh owned variant', function()
        local registry = bahamut.guildleve
        local source = 'scripts/guildleves/local.lua'
        local original = registry._byId[120007]
        local originalCatalog = registry._localCatalog
        registry.clearFromSource(source)
        local catalog = { guildleveId = 120007, category = 'local', recommendedClass = 29, variants = {} }
        for index = 1, 4 do
            catalog.variants[index] =
            {
                variant = index,
                objectiveItemId = 10008203,
                objectiveQuantity = index + 1,
                numberOfAttempts = index + 3,
            }
        end

        registry._localCatalog = { [120007] = catalog }
        bahamut._currentLoadingFile = source
        local definition = Guildleve:new(120007)
        definition.filterRecipes = registry.filterLocalRecipes
        bahamut._currentLoadingFile = nil
        local attempt =
        {
            guildleveId = 120007,
            slot = 0,
            variant = 3,
            generation = '9007199254740993',
            state = 1,
            attemptsRemaining = 4,
            recommendedClass = 29,
            objectiveItemId = 10008203,
            objectiveQuantity = 4,
            numberOfAttempts = 6,
            reconciliationHold = false,
        }
        local current = {}
        for key, value in pairs(attempt) do current[key] = value end

        local activeClass = 29
        local reads = 0
        local player =
        {
            getClass = function() return activeClass end,
            getLocalGuildleveAttempt = function(_self, id)
                assert(id == 120007)
                reads = reads + 1
                return current
            end,
        }
        local one = { id = 17, resultItemID = 10008203, resultQuantity = 1 }
        local three = { id = 18, resultItemID = 10008203, resultQuantity = 3 }
        local other = { resultItemID = 10008211, resultQuantity = 1 }
        local candidates = { other, three, one }
        local filtered = definition:filterRecipes(player, attempt, candidates)
        assert(#filtered == 1 and filtered[1] == one and #candidates == 3,
            'six attempts for four items name the one-unit recipe')

        local spare = { id = 19, resultItemID = 10008203, resultQuantity = 1 }
        local two = { id = 20, resultItemID = 10008203, resultQuantity = 2 }
        filtered = definition:filterRecipes(player, attempt, { spare, three, one })
        assert(#filtered == 2 and filtered[1] == spare and filtered[2] == one,
            'recipes that fit alike all stay, in candidate order')
        filtered = definition:filterRecipes(player, attempt, { three, two, other })
        assert(#filtered == 2 and filtered[1] == three and filtered[2] == two,
            'the whole objective list stays when no recipe fits')
        _G.getRecipeResolver = function()
            return
            {
                getRecipeIdsForCrafter = function(classId, itemId)
                    assert(classId == 29)
                    assert(itemId == 10008203, 'the objective item is the second argument')
                    return { 1, 2, 3 }
                end,
                getRecipeById = function(id) return candidates[id] end,
            }
        end
        filtered = definition:filterRecipes(player, attempt, nil)
        assert(#filtered == 1 and filtered[1] == one,
            'supplied recipes must be discoverable without inventory material candidates')
        activeClass = 30
        assert(#definition:filterRecipes(player, attempt, candidates) == 0)
        activeClass = 29
        for _, change in ipairs(
            { { 'generation',      '9007199254740994' }, { 'variant', 4 },
                { 'objectiveQuantity', 5 }, { 'state', 2 }, { 'attemptsRemaining', 0 },
                { 'reconciliationHold', true },
            }) do
            local saved = current[change[1]]
            current[change[1]] = change[2]
            assert(#definition:filterRecipes(player, attempt, candidates) == 0,
                'a changed native attempt must not publish stale candidates')
            current[change[1]] = saved
        end

        registry._byId[120007] = nil
        assert(#definition:filterRecipes(player, attempt, candidates) == 0)
        registry._byId[120007] = definition
        assert(reads > 0 and attempt.attemptsRemaining == 4 and attempt.state == 1 and
            current.generation == attempt.generation, 'filtering must not mutate the owned attempt')
        registry._byId[120007] = original
        registry._localCatalog = originalCatalog
    end)

    it('refuses an inert id and a wrong-class definition', function()
        local registry = bahamut.guildleve
        local source = 'scripts/guildleves/local.lua'
        -- Class-1 rows never reach the installed catalog, so an inert id has no row.
        bahamut._currentLoadingFile = 'scripts/guildleves/local.lua'
        assert(not pcall(function() Guildleve:new(120001) end))
        registry._localCatalog[120001] = localCatalogRow(120001, 1)
        assert(not pcall(function() Guildleve:new(120001) end))
        registry._localCatalog[120001] = nil
        assert(registry.getById(120001) == nil)

        bahamut._currentLoadingFile = source
        assert(not pcall(function() Guildleve:new(120005, '/Director/Guildleve/Test') end))
        bahamut._currentLoadingFile = 'scripts/guildleves/regional.lua'
        assert(not pcall(function() Guildleve:new(120005) end))
        bahamut._currentLoadingFile = 'scripts/guildleves/local.lua'
        assert(not pcall(function() Guildleve:new(99997) end))
        assert(registry.getById(120005) == nil and registry.getById(99997) == nil)

        bahamut._currentLoadingFile = source
        local definition = Guildleve:new(120005)
        bahamut._currentLoadingFile = nil
        assert(definition.recommendedClass == 30)
        definition.recommendedClass = 29
        assert(not pcall(function() registry.validateLocalDefinitions(false) end),
            'a definition class that differs from its catalog row is refused')
        definition.recommendedClass = 30
        assert(registry.validateLocalDefinitions(false))
    end)

    it('rejects invalid and duplicate Guildleve ids', function()
        assert(not pcall(function() Guildleve:new(0) end))
        assert(not pcall(function() Guildleve:new(1.5) end))
        Guildleve:new(99998)
        assert(not pcall(function() Guildleve:new(99998) end))
        bahamut.guildleve._byId[99998] = nil
    end)
end)
