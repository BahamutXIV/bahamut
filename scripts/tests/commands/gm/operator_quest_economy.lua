-----------------------------------
-- Spec: GM Operator Quest Economy
-----------------------------------

dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/message_type.lua')

local function newSandboxEnv()
    local env = {}
    for _, name in ipairs(
        {
            'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
            'select', 'string', 'table', 'math', 'print', 'assert',
            'setmetatable', 'getmetatable', 'unpack',
        }) do
        env[name] = _G[name]
    end

    env._G                               = env
    env.bahamut                          =
    {
        actorId = bahamut.actorId,
        inventoryLocation =
        {
            NORMAL = 0,
            CURRENCY = 99,
            KEYITEMS = 100,
        },
        -- Real enum tables: converted commands read these at run time.
        item = bahamut.item,
        messageType = bahamut.messageType,
        gameMessage = bahamut.gameMessage,
        nameKey = bahamut.nameKey,
        quest =
        {
            TEST_QUEST = 110005,
            COMPLETE_QUEST = 110006,
            AVAILABLE_QUEST = 110007,
            _byName =
            {
                TEST_QUEST = 110005,
                COMPLETE_QUEST = 110006,
                AVAILABLE_QUEST = 110007,
            },
        },
    }
    local gmCommandsChunk, gmCommandsErr = loadfile('scripts/globals/gm_commands.lua')
    assert(gmCommandsChunk, 'failed to load gm commands: ' .. tostring(gmCommandsErr))
    setfenv(gmCommandsChunk, env)
    gmCommandsChunk()
    return env
end

local function loadCommand(name)
    local env = newSandboxEnv()
    local utilsChunk, utilsErr = loadfile('scripts/utils/utils.lua')
    assert(utilsChunk, 'failed to load utils: ' .. tostring(utilsErr))
    setfenv(utilsChunk, env)
    utilsChunk()
    local itemLookupChunk, itemLookupErr = loadfile('scripts/utils/item_lookup.lua')
    assert(itemLookupChunk, 'failed to load item lookup: ' .. tostring(itemLookupErr))
    setfenv(itemLookupChunk, env)
    itemLookupChunk()
    local chunk, err = loadfile('scripts/commands/gm/' .. name .. '.lua')
    assert(chunk, 'failed to load ' .. name .. ': ' .. tostring(err))
    setfenv(chunk, env)
    return chunk(), env
end

describe('gm quest and economy', function()
    local function makePackage(hasItem, getItemCount)
        local calls = { add = {}, remove = {} }
        local package =
        {
            hasItem = function(_self, itemId, quantity)
                return hasItem and hasItem(itemId, quantity) or false
            end,
            getItemCount = function(_self, itemId)
                return getItemCount and getItemCount(itemId) or 0
            end,
            addItem = function(_self, itemId, quantity, quality)
                table.insert(calls.add, { itemId, quantity, quality })
                return 0
            end,
            removeItem = function(_self, itemId, quantity, quality)
                table.insert(calls.remove, { itemId, quantity, quality })
            end,
        }
        return package, calls
    end

    local function makePlayer()
        local messages = {}
        local operations = { addQuest = {}, completeQuest = {}, abandonQuest = {}, addExp = {} }
        local packages = {}
        local player =
        {
            sendMessage = function(_self, messageType, sender, message)
                table.insert(messages, { messageType, sender, message })
            end,
            getStaticActor = nil,
            getQuest = function(_self, questId)
                if questId == 110005 then
                    return { questId = questId }
                end

                return nil
            end,
            hasCompletedQuest = function(_self, questId)
                return questId == 110006
            end,
            addQuest = function(_self, quest)
                table.insert(operations.addQuest, quest)
            end,
            completeQuest = function(_self, quest)
                table.insert(operations.completeQuest, quest)
            end,
            abandonQuest = function(_self, quest)
                table.insert(operations.abandonQuest, quest)
            end,
            addExp = function(_self, amount)
                table.insert(operations.addExp, amount)
            end,
            getItemPackage = function(_self, packageId)
                return packages[packageId]
            end,
        }

        local normal, normalCalls = makePackage(function(itemId, quantity)
            return itemId == 3020006 and quantity <= 2
        end)
        local currency, currencyCalls = makePackage(function(itemId, quantity)
            return itemId == 1000001 and quantity <= 10
        end, function()
            return 0
        end)
        local keyItems, keyItemCalls = makePackage(function(itemId)
            return itemId == 2000001
        end)
        packages[0] = normal
        packages[99] = currency
        packages[100] = keyItems

        return player,
            messages,
            operations,
            {
                normal = normalCalls,
                currency = currencyCalls,
                keyItems = keyItemCalls,
            }
    end

    local function installQuestRegistry(env)
        local byName =
        {
            TestQuest = { actorId = 0xA0F00000 + 110005, actorName = 'TestQuest' },
            CompleteQuest = { actorId = 0xA0F00000 + 110006, actorName = 'CompleteQuest' },
            AvailableQuest = { actorId = 0xA0F00000 + 110007, actorName = 'AvailableQuest' },
        }
        env.getStaticActor = function(name)
            return byName[name]
        end
        env.getStaticActorById = function(actorId)
            for _, actor in pairs(byName) do
                if actor.actorId == actorId then
                    return actor
                end
            end

            return nil
        end
        env.getItemData = function(itemId)
            local categories =
            {
                [1000001] = { 'Money/MoneyStandard', 999999999 },
                [1000002] = { 'Money/MoneyStandard', 999 },
                [2000001] = { 'Important/ImportantItemStandard', 1 },
                [3020006] = { 'Normal/PotionItem', 99 },
            }
            local entry = categories[itemId]
            return entry ~= nil and
                { itemId = itemId, category = entry[1], maxStack = entry[2] } or nil
        end
    end

    it('preserves the GM quest resolver parsing and actor-id mask', function()
        local _, env = loadCommand('additem')
        local prefix = 0xA0F00000
        local registryActor = { actorId = prefix + 110005 }
        local fallbackActor = { actorId = prefix + 77 }
        local fallbackCalls = 0
        env.getStaticActorById = function(actorId)
            return actorId == registryActor.actorId and registryActor or nil
        end
        env.getStaticActor = function(name)
            fallbackCalls = fallbackCalls + 1
            return name == 'LegacyName' and fallbackActor or nil
        end

        local resolve = env.bahamut.gmCommands.resolveQuest
        local actor, questId = resolve('Test Quest')
        assert(actor == registryActor and questId == 110005,
            'normalized registry names should resolve through the actor-id lookup')
        actor, questId = resolve('110005')
        assert(actor == registryActor and questId == 110005,
            'integral numeric ids should resolve through the actor-id lookup')
        actor, questId = resolve('LegacyName')
        assert(actor == fallbackActor and questId == 77,
            'registry misses should retain direct static-name fallback')

        for _, spelling in ipairs({ 'test_quest', '  Test  Quest ', "Test Quest'" }) do
            actor, questId = resolve(spelling)
            assert(actor == registryActor and questId == 110005, spelling)
        end

        assert(resolve(nil) == nil and resolve('') == nil, 'missing inputs should not resolve')
        assert(resolve('0') == nil and resolve('1.5') == nil and resolve('1048576') == nil,
            'numeric ids must remain integral and within the 20-bit quest-id mask')
        assert(resolve('Complete Quest') == nil,
            'a registry hit with no actor must not fall back to static-name lookup')
        assert(fallbackCalls == 1, 'only the registry miss should use static-name fallback')

        env.getStaticActor = function()
            return { actorId = prefix - 1 }
        end
        assert(resolve('WrongPrefix') == nil, 'actors outside the quest-id mask should be rejected')
        env.getStaticActor = function()
            return {}
        end
        assert(resolve('MissingActorId') == nil, 'actors without actorId should be rejected')
    end)

    it('defaults omitted additem quantity and quality for both IDs and names', function()
        local command, env = loadCommand('additem')
        local player, messages, _, packages = makePlayer()
        env.getItemData = function(value)
            if value == 3020006 or value == 'Potion' then
                return { itemId = 3020006, category = 'Normal/PotionItem', maxStack = 99 }
            end

            if value == 'Ambiguous Name' then
                return nil, { 1, 3, 4 }
            end

            if value == 1 or value == 3 then
                return { itemId = value, category = 'Normal/PotionItem', maxStack = 99 }
            end

            if value == 4 then
                return { itemId = value, category = 'Important/ImportantItemStandard', maxStack = 1 }
            end
        end
        command.onTrigger(player, '3020006')
        command.onTrigger(player, 'Potion')
        command.onTrigger(player, 'Potion', '2')
        command.onTrigger(player, 'Potion', '3', '1')
        assert(#packages.normal.add == 4)
        for index = 1, 2 do
            assert(packages.normal.add[index][1] == 3020006 and
                packages.normal.add[index][2] == 1 and packages.normal.add[index][3] == 1)
        end

        assert(packages.normal.add[3][2] == 2 and packages.normal.add[3][3] == 1)
        assert(packages.normal.add[4][2] == 3 and packages.normal.add[4][3] == 1)
        for _, values in ipairs({ { 'bad' }, { '0' }, { '-1' }, { '1.5' }, { '100' }, { '1', 'bad' }, { '1', '-1' }, { '1', '256' }, { '1', '0.5' } }) do
            command.onTrigger(player, 'Potion', unpack(values))
        end

        local beforeAmbiguous = #messages
        command.onTrigger(player, 'Ambiguous Name')
        assert(#messages == beforeAmbiguous + 2)
        assert(messages[beforeAmbiguous + 1][1] == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[beforeAmbiguous + 1][3] == 'Ambiguous item "Ambiguous Name". Candidate Normal item IDs: 1, 3.')
        assert(messages[beforeAmbiguous + 2][3] == 'Usage: !additem <item id or name> [quantity] [quality]')
        assert(#packages.normal.add == 4, 'candidate output must refuse and exclude unsupported IDs')
        for _, value in ipairs({ '4', 'Missing Item', 'Potion%' }) do
            local beforeRefusal = #messages
            command.onTrigger(player, value)
            assert(#messages == beforeRefusal + 2)
            assert(messages[beforeRefusal + 1][3] == 'Unknown item "' .. value .. '".')
        end

        assert(#packages.normal.add == 4, 'supplied invalid values and unresolved names must not fall back to defaults')
    end)

    it('refuses additem for items the client has no name for', function()
        local command, env = loadCommand('additem')
        local player, messages, _, packages = makePlayer()
        env.getItemData = function(value)
            if value == 4020308 then
                return { itemId = 4020308, name = '[en]', category = 'Normal/StandardItem', maxStack = 1 }
            end

            if value == 6040009 then
                return { itemId = 6040009, name = 'Bronze Chaser Hammer', category = 'Normal/ToolItem', maxStack = 1 }
            end
        end
        command.onTrigger(player, '4020308')
        assert(#messages == 2 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1][3] == 'Item 4020308 has no client name and cannot be added.')
        assert(packages.normal == nil or #packages.normal.add == 0, 'an unnamed item must not be added')
        command.onTrigger(player, '6040009')
        assert(#packages.normal.add == 1 and packages.normal.add[1][1] == 6040009)
    end)

    it('does not report additem success after inventory admission refuses it', function()
        local command, env = loadCommand('additem')
        local player, messages = makePlayer()
        installQuestRegistry(env)
        player.getItemPackage = function()
            return { addItem = function() return 1 end }
        end
        command.onTrigger(player, '3020006')
        assert(#messages == 2 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1][3] == 'The inventory could not accept 1 x item 3020006.')
    end)

    it('does not report addkeyitem success after inventory admission refuses it', function()
        local command, env = loadCommand('addkeyitem')
        local player, messages = makePlayer()
        installQuestRegistry(env)
        player.getItemPackage = function()
            return { addItem = function() return 1 end }
        end
        command.onTrigger(player, 2000001)
        assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1][3]:find('could not be added', 1, true), 'a refused key item add must not report success')
    end)

    it('validates economy values before package or experience operation', function()
        local player, _, operations, packages = makePlayer()

        local addItem, addItemEnv = loadCommand('additem')
        installQuestRegistry(addItemEnv)
        addItem.onTrigger(player, 3020006, 2, 0)
        addItem.onTrigger(player, 1000001, 2, 1)
        addItem.onTrigger(player, 3020006, 100, 1)
        addItem.onTrigger(player, 3020006, 2, 256)
        addItem.onTrigger(player, 0, 2, 1)
        assert(#packages.normal.add == 1,
            'additem should enforce catalog category, max stack, and uint8 quality')

        local delItem, delItemEnv = loadCommand('delitem')
        installQuestRegistry(delItemEnv)
        delItem.onTrigger(player, 3020006)
        delItem.onTrigger(player, 1000001)
        delItem.onTrigger(player, 0)
        assert(#packages.normal.remove == 1,
            'delitem should remove only a held normal catalog entry')

        local addKey, addKeyEnv = loadCommand('addkeyitem')
        installQuestRegistry(addKeyEnv)
        addKey.onTrigger(player, 2000001)
        addKey.onTrigger(player, 3020006)
        addKey.onTrigger(player, 0)
        assert(#packages.keyItems.add == 1,
            'addkeyitem should accept only important catalog entries')

        local delKey, delKeyEnv = loadCommand('delkeyitem')
        installQuestRegistry(delKeyEnv)
        delKey.onTrigger(player, 2000001)
        delKey.onTrigger(player, 3020006)
        delKey.onTrigger(player, 0)
        assert(#packages.keyItems.remove == 1,
            'delkeyitem should remove only a held important catalog entry')

        local exp, expEnv = loadCommand('givexp')
        installQuestRegistry(expEnv)
        exp.onTrigger(player, 25)
        exp.onTrigger(player, 4294967295)
        exp.onTrigger(player, 4294967296)
        exp.onTrigger(player, 0)
        assert(#operations.addExp == 2 and operations.addExp[1] == 25
            and operations.addExp[2] == 4294967295,
            'givexp should accept only positive uint32 amounts')

        local addCurrency, addCurrencyEnv = loadCommand('addcurrency')
        installQuestRegistry(addCurrencyEnv)
        addCurrency.onTrigger(player, 1000002, 3)
        addCurrency.onTrigger(player, 1000002, 1000)
        addCurrency.onTrigger(player, 3020006, 3)
        addCurrency.onTrigger(player, 9999999, 3)
        assert(#packages.currency.add == 1,
            'addcurrency should reject known non-money and unknown numeric IDs')

        local delCurrency, delCurrencyEnv = loadCommand('delcurrency')
        installQuestRegistry(delCurrencyEnv)
        delCurrency.onTrigger(player, 1000001, 3)
        delCurrency.onTrigger(player, 3020006, 1)
        delCurrency.onTrigger(player, 1000001, 99)
        assert(#packages.currency.remove == 1,
            'delcurrency should reject non-money entries and unavailable amounts')
    end)

    -- Names key through the shared rule, as the native item lookup does.
    local function installNamedItems(env)
        local nameKey   = bahamut.nameKey
        local rows      =
        {
            [1000001] = { 'Money/MoneyStandard', 999999999 },
            [1000011] = { 'Money/MoneyCrystal', 99999 },
            [1000012] = { 'Money/MoneyCrystal', 99999 },
            [1000101] = { 'Money/MoneyStandard', 999999 },
            [2000001] = { 'Important/ImportantItemStandard', 1 },
            [2000002] = { 'Important/ImportantItemStandard', 1 },
            [3020006] = { 'Normal/PotionItem', 99 },
            [3020007] = { 'Normal/PotionItem', 99 },
        }
        local names     =
        {
            FIRE_CRYSTAL         = 1000011,
            GIL                  = 1000001,
            PUGILISTS_GUILD_MARK = 1000101,
            POTION               = 3020006,
            ADVENTURERS_TOKEN    = 2000001,
        }
        env.getItemData = function(value)
            if type(value) == 'string' then
                local key = nameKey(value)
                if key == 'SHARED_NAME' then
                    return nil, { 1000011, 1000012, 2000001, 2000002, 3020006, 3020007 }
                end

                if key == 'POTION_NAME' then
                    return nil, { 3020006 }
                end

                value = names[key]
            end

            local entry = rows[value]
            return entry ~= nil and
                { itemId = value, category = entry[1], maxStack = entry[2] } or nil
        end
    end

    describe('currency names', function()
        local install = installNamedItems

        local function lastMessages(messages, count)
            local first = #messages - count + 1
            return messages[first][3], messages[first + 1] and messages[first + 1][3]
        end

        it('adds currency by underscore name, quoted display name, and numeric id', function()
            local command, env = loadCommand('addcurrency')
            install(env)
            local player, messages, _, packages = makePlayer()
            command.onTrigger(player, 'fire_crystal', 50)
            command.onTrigger(player, 'Fire Crystal', 5)
            command.onTrigger(player, '1000011', 2)
            command.onTrigger(player, 1000011, 1)
            assert(#packages.currency.add == 4)
            for index, amount in ipairs({ 50, 5, 2, 1 }) do
                assert(packages.currency.add[index][1] == 1000011
                    and packages.currency.add[index][2] == amount)
            end

            assert(messages[1][3] == 'Added 50 x item 1000011.')
        end)

        it('reads apostrophe, space, and underscore spellings as one currency name', function()
            for _, name in ipairs({ "Pugilists' Guild Mark", 'Pugilists Guild Mark', 'pugilists_guild_mark' }) do
                local add, addEnv = loadCommand('addcurrency')
                install(addEnv)
                local addPlayer, _, _, addPackages = makePlayer()
                add.onTrigger(addPlayer, name, 2)
                assert(#addPackages.currency.add == 1 and addPackages.currency.add[1][1] == 1000101, name)

                local del, delEnv = loadCommand('delcurrency')
                install(delEnv)
                local delPlayer, delMessages = makePlayer()
                del.onTrigger(delPlayer, name, 2)
                assert(delMessages[1][1] == bahamut.messageType.SYSTEM_ERROR, name)
                assert(delMessages[1][3] == 'You do not hold 2 x item 1000101.', name)
            end
        end)

        it('refuses unknown, non-Money, and malformed currency arguments', function()
            local command, env = loadCommand('addcurrency')
            install(env)
            local player, messages, _, packages = makePlayer()
            for _, value in ipairs({ 'Missing Crystal', 'Potion', '3020006', '9999999', '0', '-1', '1.5' }) do
                local before = #messages
                command.onTrigger(player, value, 1)
                assert(#messages == before + 2, value)
                assert(messages[before + 1][1] == bahamut.messageType.SYSTEM_ERROR)
                assert(messages[before + 1][3] == 'Unknown currency "' .. value .. '".', value)
                assert(messages[before + 2][3] == 'Usage: !addcurrency <currency id or name> <amount>')
            end

            command.onTrigger(player, nil, 1)
            assert(#packages.currency.add == 0, 'refused currency arguments must not mutate')
        end)

        it('lists only Money candidate ids for an ambiguous currency name', function()
            local command, env = loadCommand('addcurrency')
            install(env)
            local player, messages, _, packages = makePlayer()
            command.onTrigger(player, 'Shared Name', 1)
            local text, usage = lastMessages(messages, 2)
            assert(text == 'Ambiguous currency "Shared Name". Candidate Money IDs: 1000011, 1000012.', text)
            assert(usage == 'Usage: !addcurrency <currency id or name> <amount>')
            command.onTrigger(player, 'Potion Name', 1)
            text = lastMessages(messages, 2)
            assert(text == 'Unknown currency "Potion Name".', text)
            assert(#packages.currency.add == 0)
        end)

        it('adds the authoritative gil item and refuses a zero amount', function()
            local command, env = loadCommand('addcurrency')
            install(env)
            local player, messages, _, packages = makePlayer()
            command.onTrigger(player, 'GIL', 5)
            assert(#packages.currency.add == 1 and packages.currency.add[1][1] == 1000001
                and packages.currency.add[1][2] == 5, 'addcurrency GIL should add item 1000001')
            assert(messages[1][3] == 'Added 5 x item 1000001.')

            local before = #messages
            command.onTrigger(player, 'GIL', 0)
            assert(#packages.currency.add == 1, 'a zero gil amount must not mutate')
            assert(messages[before + 1][1] == bahamut.messageType.SYSTEM_ERROR)
        end)

        it('does not report addcurrency success after the package refuses it', function()
            local command, env = loadCommand('addcurrency')
            install(env)
            local player, messages = makePlayer()
            player.getItemPackage = function()
                return { getItemCount = function() return 0 end, addItem = function() return 1 end }
            end
            command.onTrigger(player, 'GIL', 5)
            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR)
            assert(messages[1][3] == 'The currency package could not accept 5 x item 1000001.', messages[1][3])
        end)

        it('removes currency by name through delcurrency', function()
            local command, env = loadCommand('delcurrency')
            install(env)
            local player, messages, _, packages = makePlayer()
            command.onTrigger(player, 'gil', 3)
            command.onTrigger(player, 'Gil', 99)
            command.onTrigger(player, 'Potion', 1)
            command.onTrigger(player, 'Shared Name', 1)
            assert(#packages.currency.remove == 1 and packages.currency.remove[1][1] == 1000001
                and packages.currency.remove[1][2] == 3)
            assert(messages[1][3] == 'Requested removal of 3 x item 1000001.')
            assert(messages[2][1] == bahamut.messageType.SYSTEM_ERROR)
            assert(messages[2][3] == 'You do not hold 99 x item 1000001.')
            assert(messages[3][3] == 'Unknown currency "Potion".')
            assert(messages[4][3] == 'Usage: !delcurrency <currency id or name> <amount>')
            assert(messages[5][3] == 'Ambiguous currency "Shared Name". Candidate Money IDs: 1000011, 1000012.')
        end)
    end)

    describe('item and key item names', function()
        local specs =
        {
            {
                command = 'delitem',
                package = 'normal',
                held = 3020006,
                name = 'Potion',
                id = '3020006',
                noun = 'item',
                ambiguousLabel = 'Candidate Normal item IDs',
                candidates = '3020006, 3020007',
                removed = 'Requested removal of 1 x item 3020006.',
            },
            {
                command = 'addkeyitem',
                package = 'keyItems',
                held = 2000001,
                name = "Adventurer's Token",
                id = '2000001',
                noun = 'key item',
                ambiguousLabel = 'Candidate key item IDs',
                candidates = '2000001, 2000002',
                added = 'Added key item item 2000001.',
            },
            {
                command = 'delkeyitem',
                package = 'keyItems',
                held = 2000001,
                name = 'Adventurers_Token',
                id = '2000001',
                noun = 'key item',
                ambiguousLabel = 'Candidate key item IDs',
                candidates = '2000001, 2000002',
                removed = 'Requested removal of key item item 2000001.',
            },
        }

        for _, case in ipairs(specs) do
            describe(case.command, function()
                local function run(argument)
                    local command, env = loadCommand(case.command)
                    installNamedItems(env)
                    local player, messages, _, packages = makePlayer()
                    command.onTrigger(player, argument)
                    return messages, packages[case.package]
                end

                local function applied(calls)
                    return (case.added ~= nil and calls.add or calls.remove)
                end

                it('takes a name and a numeric id', function()
                    for _, argument in ipairs({ case.name, case.id }) do
                        local messages, calls = run(argument)
                        local list = applied(calls)
                        assert(#list == 1 and list[1][1] == case.held, argument)
                        assert(messages[1][3] == (case.added or case.removed), argument)
                    end
                end)

                it('names an unknown argument and ends with usage', function()
                    for _, argument in ipairs({ 'Missing Thing', '9999999' }) do
                        local messages, calls = run(argument)
                        assert(#applied(calls) == 0, argument)
                        assert(messages[1][1] == bahamut.messageType.SYSTEM_ERROR)
                        assert(messages[1][3] == string.format('Unknown %s "%s".', case.noun, argument), argument)
                        assert(messages[2][3] == string.format('Usage: !%s <%s id or name>',
                            case.command, case.noun), argument)
                    end
                end)

                it('lists sorted candidate ids for an ambiguous name', function()
                    local messages, calls = run('Shared Name')
                    assert(#applied(calls) == 0)
                    assert(messages[1][3] == string.format('Ambiguous %s "Shared Name". %s: %s.',
                        case.noun, case.ambiguousLabel, case.candidates), messages[1][3])
                end)
            end)
        end
    end)
end)
