-----------------------------------
-- Spec: Consumables
-- Unit coverage for scripts/globals/items/consumables.lua with mocked handles:
-- potion recovery and caps, exact native food requests, cleanse medicines,
-- generic medicine animations and consume-one. Native food checks own save/expiry.
-----------------------------------

dofile('scripts/tests/helpers/log_sandbox.lua')

describe('consumable item globals', function()
    local function loadConsumables()
        local chunk, err = loadfile('scripts/globals/items/consumables.lua')
        assert(chunk,
            'failed to load scripts/globals/items/consumables.lua: ' .. tostring(err))
        local env = { bahamut = { log = bahamut.test.log.new() }, math = math }
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'print', 'assert', 'pcall',
                'setmetatable', 'getmetatable', 'unpack', 'loadfile',
            }) do
            env[name] = _G[name]
        end

        env._G = env
        env.bit = bit
        local modules = {}
        env.require = function(name)
            if modules[name] == nil then
                modules[name] = env.dofile('scripts/' .. name .. '.lua') or true
            end

            return modules[name]
        end
        env.dofile = function(path)
            local child, childErr = loadfile(path)
            assert(child, 'failed to load ' .. path .. ': ' .. tostring(childErr))
            setfenv(child, env)
            return child()
        end
        env.dofile('scripts/enum/animation.lua')
        env.dofile('scripts/enum/item.lua')
        env.dofile('scripts/enum/modifier.lua')
        env.dofile('scripts/enum/status_effect.lua')
        env.dofile('scripts/data/consumables.lua')
        setfenv(chunk, env)
        chunk()
        return env
    end

    local function makePlayer(options)
        options = options or {}
        local calls = {}
        local statuses = {}
        local player =
        {
            mpMax = options.mpMax or 500,
            statusEffects =
            {
                hasStatusEffect = function(_self, statusId)
                    if options.rejectStatus then
                        return false
                    end

                    return statuses[statusId] == true
                end,
            },
            getID = function() return 0x100 end,
            getMaxHP = function() return options.maxHP or 1000 end,
            getItemPackage = function(_self, packageId)
                table.insert(calls, { 'getItemPackage', packageId })
                return
                {
                    getItemAtSlot = function(_package, slot)
                        table.insert(calls, { 'getItemAtSlot', slot })
                        if options.noStack then
                            return nil
                        end

                        return
                        {
                            itemId = options.itemId,
                            quantity = options.quantity or 1,
                            quality = options.quality or 1,
                            serverItemId = not options.missingInstance and '9007199254740993' or nil,
                        }
                    end,
                    removeItemAtSlot = function(_package, slot, quantity)
                        table.insert(calls, { 'removeItemAtSlot', slot, quantity })
                    end,
                }
            end,
            useResourceMedicine = function(_self, reference)
                table.insert(calls, { 'useResourceMedicine', reference })
                return not options.rejectMedicine
            end,
            useProtectMedicine = function(_self, reference)
                table.insert(calls, { 'useProtectMedicine', reference })
                return not options.rejectMedicine
            end,
            useAttributeMedicine = function(_self, reference)
                table.insert(calls, { 'useAttributeMedicine', reference })
                return not options.rejectMedicine
            end,
            useHarmfulMedicine = function(_self, reference)
                table.insert(calls, { 'useHarmfulMedicine', reference })
                return not options.rejectMedicine
            end,
            useTonicMedicine = function(_self, reference)
                table.insert(calls, { 'useTonicMedicine', reference })
                return not options.rejectMedicine
            end,
            useCleanseMedicine = function(_self, reference)
                table.insert(calls, { 'useCleanseMedicine', reference })
                return not options.rejectMedicine and not options.pendingMedicine
            end,
            useFood = function(_self, package, slot, instance, itemId, quantity, quality, targetId)
                table.insert(calls, { 'useFood', package, slot, instance, itemId, quantity, quality, targetId })
                return not options.rejectFood
            end,
            addStatusEffect = function(_self, statusId, tier, magnitude, duration, tick)
                table.insert(calls, { 'addStatusEffect', statusId, tier, magnitude, duration, tick })
                statuses[statusId] = true
            end,
            removeStatusEffect = function(_self, statusId)
                table.insert(calls, { 'removeStatusEffect', statusId })
                statuses[statusId] = nil
            end,
            addMod = function(_self, modifier, amount)
                table.insert(calls, { 'addMod', modifier, amount })
            end,
            subtractMod = function(_self, modifier, amount)
                table.insert(calls, { 'subtractMod', modifier, amount })
            end,
            addHP = function(_self, amount)
                table.insert(calls, { 'addHP', amount })
            end,
            addMP = function(_self, amount)
                table.insert(calls, { 'addMP', amount })
            end,
            playAnimation = function(_self, animationId)
                table.insert(calls, { 'playAnimation', animationId })
            end,
            raise = function(_self, actorId, chance)
                table.insert(calls, { 'raise', actorId, chance })
            end,
        }
        return player, calls
    end

    local function findCall(calls, name)
        for _, call in ipairs(calls) do
            if call[1] == name then
                return call
            end
        end

        return nil
    end

    local function countCalls(calls, name)
        local count = 0
        for _, call in ipairs(calls) do
            if call[1] == name then
                count = count + 1
            end
        end

        return count
    end

    it('dispatches restoration to its native owner without separate effect or debit', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3020001 })
        local reference = { actorId = 0x100, itemPackage = 1, slot = 4 }
        assert(env.bahamut.itemUse.dispatch(player, 3020001, reference, nil))
        local use = findCall(calls, 'useResourceMedicine')
        assert(use ~= nil and use[2] == reference)
        assert(findCall(calls, 'addHP') == nil and findCall(calls, 'addMP') == nil)
        assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'removeItemAtSlot') == nil)
        assert(countCalls(calls, 'playAnimation') == 1)
    end)

    it('does not publish success or fall back to generic restoration after native refusal', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3020001, rejectMedicine = true })
        local reference = { actorId = 0x100, itemPackage = 1, slot = 4 }
        env.bahamut.itemUse.dispatch(player, 3020001, reference, nil)
        assert(countCalls(calls, 'useResourceMedicine') == 1)
        assert(findCall(calls, 'addHP') == nil and findCall(calls, 'removeItemAtSlot') == nil)
        assert(findCall(calls, 'playAnimation') == nil)
    end)

    it('routes standard Tonic to one native owner without effect first or a second animation', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3020412 })
        local reference = { actorId = 0x100, itemPackage = 1, slot = 4 }
        assert(env.bahamut.itemUse.dispatch(player, 3020412, reference, { actorId = 0x101 }))
        local use = findCall(calls, 'useTonicMedicine')
        assert(use ~= nil and use[2] == reference and countCalls(calls, 'useTonicMedicine') == 1)
        assert(findCall(calls, 'raise') == nil and findCall(calls, 'addStatusEffect') == nil)
        assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
    end)

    it('refuses standard Tonic without native custody and preserves every Lua effect and debit', function()
        local env = loadConsumables()
        for _, missing in ipairs({ false, true }) do
            local player, calls = makePlayer({ itemId = 3020412, rejectMedicine = true })
            if missing then player.useTonicMedicine = nil end

            env.bahamut.itemUse.dispatch(player, 3020412, { actorId = 0x100, itemPackage = 1, slot = 4 }, { actorId = 0x101 })
            assert(countCalls(calls, 'useTonicMedicine') == (missing and 0 or 1))
            assert(findCall(calls, 'raise') == nil and findCall(calls, 'addStatusEffect') == nil)
            assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
        end
    end)

    it('passes the Expectorant chance with the raise and consumes one item', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3020411 })
        env.bahamut.itemUse.dispatch(player, 3020411, { actorId = 0x100, itemPackage = 1, slot = 4 }, { actorId = 0x101 })
        local raise = findCall(calls, 'raise')
        assert(raise ~= nil and raise[2] == 0x101 and raise[3] == 0.6)
        assert(countCalls(calls, 'raise') == 1 and countCalls(calls, 'addStatusEffect') == 1)
        assert(countCalls(calls, 'removeItemAtSlot') == 1 and countCalls(calls, 'playAnimation') == 1)
    end)

    local harmfulMedicines =
    {
        { name = 'Blinding',   itemId = 3020301 },
        { name = 'Poison',     itemId = 3020306 },
        { name = 'Paralyzing', itemId = 3020304 },
        { name = 'Silencing',  itemId = 3020302 },
        { name = 'Sleeping',   itemId = 3020303 },
    }

    it('routes each harmful medicine to its native owner with no Lua status debit or animation', function()
        for _, medicine in ipairs(harmfulMedicines) do
            local env = loadConsumables()
            local player, calls = makePlayer({ itemId = medicine.itemId })
            local reference = { actorId = 0x100, itemPackage = 1, slot = 4 }
            assert(env.bahamut.itemUse.dispatch(player, medicine.itemId, reference, { actorId = 0x101 }), medicine.name)
            local use = findCall(calls, 'useHarmfulMedicine')
            assert(use ~= nil and use[2] == reference and countCalls(calls, 'useHarmfulMedicine') == 1, medicine.name)
            assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'removeItemAtSlot') == nil, medicine.name)
            assert(findCall(calls, 'playAnimation') == nil and findCall(calls, 'useResourceMedicine') == nil, medicine.name)
        end
    end)

    it('refuses each harmful medicine when its native owner refuses or is missing', function()
        for _, medicine in ipairs(harmfulMedicines) do
            for _, missing in ipairs({ false, true }) do
                local env = loadConsumables()
                local player, calls = makePlayer({ itemId = medicine.itemId, rejectMedicine = true })
                if missing then player.useHarmfulMedicine = nil end

                env.bahamut.itemUse.dispatch(player, medicine.itemId, { actorId = 0x100, itemPackage = 1, slot = 4 }, { actorId = 0x101 })
                assert(countCalls(calls, 'useHarmfulMedicine') == (missing and 0 or 1), medicine.name)
                assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'removeItemAtSlot') == nil, medicine.name)
                assert(findCall(calls, 'playAnimation') == nil and findCall(calls, 'useResourceMedicine') == nil, medicine.name)
            end
        end
    end)

    it('dispatches Protect to its native owner without Lua status or debit', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3020501 })
        local reference = { actorId = 0x100, itemPackage = 1, slot = 4 }
        assert(env.bahamut.itemUse.dispatch(player, 3020501, reference, nil))
        local use = findCall(calls, 'useProtectMedicine')
        assert(use ~= nil and use[2] == reference)
        assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'addMod') == nil)
        assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'useResourceMedicine') == nil)
        assert(findCall(calls, 'playAnimation') == nil)
    end)

    it('does not debit or add Protect after native refusal', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3020501, rejectMedicine = true })
        env.bahamut.itemUse.dispatch(player, 3020501, { actorId = 0x100, itemPackage = 1, slot = 4 }, nil)
        assert(countCalls(calls, 'useProtectMedicine') == 1)
        assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'addMod') == nil)
        assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
    end)

    it('dispatches Shell to the finite native owner without a Lua effect or marker', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3020502 })
        local reference = { actorId = 0x100, itemPackage = 1, slot = 4 }
        assert(env.bahamut.itemUse.dispatch(player, 3020502, reference, nil))
        local use = findCall(calls, 'useProtectMedicine')
        assert(use ~= nil and use[2] == reference)
        assert(countCalls(calls, 'useProtectMedicine') == 1)
        assert(findCall(calls, 'useResourceMedicine') == nil)
        assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'addMod') == nil)
        assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
    end)

    it('publishes no Shell success after native refusal', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3020502, rejectMedicine = true })
        assert(env.bahamut.itemUse.dispatch(player, 3020502,
            { actorId = 0x100, itemPackage = 1, slot = 4 }, nil))
        assert(countCalls(calls, 'useProtectMedicine') == 1)
        assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'addMod') == nil)
        assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
    end)

    it('routes all eighteen Attribute profiles to native publication custody', function()
        local env = loadConsumables()
        for _, itemId in ipairs(
            {
                3020511, 3020512, 3020513, 3020514, 3020515, 3020516, 3020517,
                3020521, 3020522, 3020523, 3020524, 3020525, 3020526,
                3020527, 3020528, 3020529, 3020536, 3020537,
            }) do
            local player, calls = makePlayer({ itemId = itemId })
            local reference = { actorId = 0x100, itemPackage = 1, slot = 4 }
            assert(env.bahamut.itemUse.dispatch(player, itemId, reference, nil))
            local use = findCall(calls, 'useAttributeMedicine')
            assert(use ~= nil and use[2] == reference)
            assert(countCalls(calls, 'useAttributeMedicine') == 1)
            assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'addMod') == nil)
            assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
            assert(findCall(calls, 'useResourceMedicine') == nil and findCall(calls, 'useProtectMedicine') == nil)
        end
    end)

    it('publishes no Lua Attribute effect or debit after native refusal', function()
        local env = loadConsumables()
        for _, itemId in ipairs({ 3020511, 3020512, 3020521, 3020537 }) do
            local player, calls = makePlayer({ itemId = itemId, rejectMedicine = true })
            env.bahamut.itemUse.dispatch(player, itemId, { actorId = 0x100, itemPackage = 1, slot = 4 }, nil)
            assert(countCalls(calls, 'useAttributeMedicine') == 1)
            assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'addMod') == nil)
            assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
        end
    end)

    it('refuses missing native Attribute custody without a Lua fallback', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3020537 })
        player.useAttributeMedicine = nil
        env.bahamut.itemUse.dispatch(player, 3020537, { actorId = 0x100, itemPackage = 1, slot = 4 }, nil)
        assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'addMod') == nil)
        assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
    end)

    it('preserves the three held DEX Accuracy profiles without effects or debit', function()
        local env = loadConsumables()
        for _, itemId in ipairs({ 3020518, 3020519, 3020520 }) do
            local player, calls = makePlayer({ itemId = itemId })
            env.bahamut.itemUse.dispatch(player, itemId, { actorId = 0x100, itemPackage = 1, slot = 4 }, nil)
            assert(findCall(calls, 'useAttributeMedicine') == nil)
            assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'addMod') == nil)
            assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
        end
    end)

    it('prepares the exact instance for native food use without Lua effects or debit', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3010003, quantity = 2 })
        local reference = { actorId = 0x100, itemPackage = 1, slot = 2 }
        assert(env.bahamut.itemUse.dispatch(player, 3010003, reference, { actorId = 0x100 }))
        local request = findCall(calls, 'useFood')
        assert(request ~= nil and request[2] == 1 and request[3] == 2
            and request[4] == '9007199254740993' and request[5] == 3010003
            and request[6] == 2 and request[7] == 1 and request[8] == 0x100)
        assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'addMod') == nil)
        assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
    end)

    it('has no Lua food contribution to reverse after native Well Fed expiry', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3010003 })
        env.bahamut.itemUse.dispatch(player, 3010003, { itemPackage = 1, slot = 2 }, nil)
        env.bahamut.consumables.clear(player, 'wellFed')
        assert(findCall(calls, 'subtractMod') == nil)
        assert(env.bahamut.consumables.pending[player:getID()] == nil)
    end)

    it('refuses a missing instance and foreign owner before recording food use', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3010001, missingInstance = true })
        env.bahamut.itemUse.dispatch(player, 3010001, { itemPackage = 1, slot = 2 }, nil)
        assert(findCall(calls, 'useFood') == nil and findCall(calls, 'removeItemAtSlot') == nil)
        player, calls = makePlayer({ itemId = 3010001 })
        env.bahamut.itemUse.dispatch(player, 3010001, { actorId = 0x101, itemPackage = 1, slot = 2 }, nil)
        assert(findCall(calls, 'useFood') == nil and findCall(calls, 'addMod') == nil)
    end)

    it('delegates all eight source-faithful cures to one native outcome without generic replay', function()
        local ids = { 3020401, 3020402, 3020403, 3020404, 3020406, 3020407, 3020408, 3020409 }
        for _, itemId in ipairs(ids) do
            local env = loadConsumables()
            local player, calls = makePlayer({ itemId = itemId })
            local reference = { actorId = 0x100, itemPackage = 1, slot = 6 }
            assert(env.bahamut.itemUse.dispatch(player, itemId, reference, nil))
            local selected = findCall(calls, 'useCleanseMedicine')
            assert(selected ~= nil and selected[2] == reference)
            assert(countCalls(calls, 'useCleanseMedicine') == 1)
            assert(findCall(calls, 'removeStatusEffect') == nil and findCall(calls, 'addStatusEffect') == nil)
            assert(findCall(calls, 'addMod') == nil and findCall(calls, 'subtractMod') == nil)
            assert(findCall(calls, 'addHP') == nil and findCall(calls, 'addMP') == nil)
            assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
            assert(findCall(calls, 'useResourceMedicine') == nil and findCall(calls, 'useProtectMedicine') == nil)
            assert(findCall(calls, 'useAttributeMedicine') == nil and findCall(calls, 'useHarmfulMedicine') == nil)
            assert(findCall(calls, 'useTonicMedicine') == nil and findCall(calls, 'useFood') == nil)
        end
    end)

    it('leaves every refused or unknown native cure free of generic effects and duplicate debit', function()
        local ids = { 3020401, 3020402, 3020403, 3020404, 3020406, 3020407, 3020408, 3020409 }
        for _, itemId in ipairs(ids) do
            for _, options in ipairs(
                {
                    { itemId = itemId, rejectMedicine = true },
                    { itemId = itemId, pendingMedicine = true },
                }) do
                local env = loadConsumables()
                local player, calls = makePlayer(options)
                assert(env.bahamut.itemUse.dispatch(player, itemId,
                    { actorId = 0x100, itemPackage = 1, slot = 6 }, nil))
                assert(countCalls(calls, 'useCleanseMedicine') == 1)
                assert(findCall(calls, 'removeStatusEffect') == nil and findCall(calls, 'addStatusEffect') == nil)
                assert(findCall(calls, 'addMod') == nil and findCall(calls, 'subtractMod') == nil)
                assert(findCall(calls, 'addHP') == nil and findCall(calls, 'addMP') == nil)
                assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
            end
        end
    end)

    it('refuses every cure when its native method is absent rather than using the generic branch', function()
        local ids = { 3020401, 3020402, 3020403, 3020404, 3020406, 3020407, 3020408, 3020409 }
        for _, itemId in ipairs(ids) do
            local env = loadConsumables()
            local player, calls = makePlayer({ itemId = itemId })
            player.useCleanseMedicine = nil
            assert(env.bahamut.itemUse.dispatch(player, itemId,
                { actorId = 0x100, itemPackage = 1, slot = 6 }, nil))
            assert(findCall(calls, 'useCleanseMedicine') == nil)
            assert(findCall(calls, 'removeStatusEffect') == nil and findCall(calls, 'addStatusEffect') == nil)
            assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
        end
    end)

    it('leaves uncatalogued items undispatched', function()
        local env = loadConsumables()
        local player, _ = makePlayer({ itemId = 9999999 })

        assert(env.bahamut.itemUse.dispatch(player, 9999999, { itemPackage = 1, slot = 0 }, nil) == false,
            'an uncatalogued item should not dispatch')
    end)

    it('consumes nothing when the stack is gone', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3020001, noStack = true })

        env.bahamut.itemUse.dispatch(player, 3020001, { itemPackage = 1, slot = 4 }, nil)

        assert(countCalls(calls, 'removeItemAtSlot') == 0,
            'a missing stack must not consume')
        assert(findCall(calls, 'playAnimation') == nil,
            'a missing stack must not animate')
    end)

    it('publishes no Lua success when the native food request is refused', function()
        local env = loadConsumables()
        local player, calls = makePlayer({ itemId = 3010003, rejectFood = true })

        env.bahamut.itemUse.dispatch(player, 3010003, { itemPackage = 1, slot = 2 }, nil)

        assert(countCalls(calls, 'removeItemAtSlot') == 0,
            'rejected food must not consume')
        assert(findCall(calls, 'playAnimation') == nil,
            'rejected food must not animate')
    end)

    it('routes both paired harmful medicines through one native request', function()
        local env = loadConsumables()
        for _, itemId in ipairs({ 3020307, 3020308 }) do
            local player, calls = makePlayer({ itemId = itemId })
            local reference = { actorId = 0x100, itemPackage = 1, slot = 4 }
            assert(env.bahamut.itemUse.dispatch(player, itemId, reference, { actorId = 0x101 }))
            local use = findCall(calls, 'useHarmfulMedicine')
            assert(use ~= nil and use[2] == reference and countCalls(calls, 'useHarmfulMedicine') == 1)
            assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'addMod') == nil)
            assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
            assert(findCall(calls, 'useResourceMedicine') == nil and findCall(calls, 'useProtectMedicine') == nil)
        end
    end)

    it('refuses paired harmful delivery when native custody refuses or is missing', function()
        local env = loadConsumables()
        for _, itemId in ipairs({ 3020307, 3020308 }) do
            for _, missing in ipairs({ false, true }) do
                local player, calls = makePlayer({ itemId = itemId, rejectMedicine = true })
                if missing then player.useHarmfulMedicine = nil end

                env.bahamut.itemUse.dispatch(player, itemId, { actorId = 0x100, itemPackage = 1, slot = 4 }, { actorId = 0x101 })
                assert(countCalls(calls, 'useHarmfulMedicine') == (missing and 0 or 1))
                assert(findCall(calls, 'addStatusEffect') == nil and findCall(calls, 'addMod') == nil)
                assert(findCall(calls, 'removeItemAtSlot') == nil and findCall(calls, 'playAnimation') == nil)
                assert(findCall(calls, 'useResourceMedicine') == nil and findCall(calls, 'useProtectMedicine') == nil)
            end
        end
    end)
end)
