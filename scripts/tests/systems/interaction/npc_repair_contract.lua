-----------------------------------
-- Spec: NPC Repair Contract
-----------------------------------

dofile('scripts/enum/item.lua')
dofile('scripts/enum/equipment.lua')
dofile('scripts/enum/game_message.lua')

describe('NPC repair contract', function()
    local function loadRepairer(env)
        env.bahamut = env.bahamut or {}
        env.bahamut.item = bahamut.item
        env.bahamut.equipmentSlot = bahamut.equipmentSlot
        env._G = env
        for _, name in ipairs(
            {
                'type', 'tonumber', 'tostring', 'pairs', 'ipairs', 'table', 'math',
                'assert', 'setmetatable', 'getmetatable', 'unpack',
            }) do
            env[name] = _G[name]
        end

        local chunk, err = loadfile(
            'scripts/actor_templates/populace/PopulaceItemRepairer.lua')
        assert(chunk, 'failed to load PopulaceItemRepairer.lua: ' .. tostring(err))
        setfenv(chunk, env)
        return chunk()
    end

    local function findCall(calls, name)
        for _, call in ipairs(calls) do
            if call.name == name then return call end
        end
    end

    it('maps all repair rows to equipment slots', function()
        local equipSlots = { 0, 1, 8, 10, 13, 15, 12, 14, 16, 17, 19, 21, 22 }

        for row, expectedEquipSlot in ipairs(equipSlots) do
            local queriedSlot
            local env =
            {
                getItemData = function() return nil end,
                callClientFunction = function(_player, name)
                    if name == 'talkWelcome' then return 1 end

                    if name == 'selectItem' then return row, math.floor((row + 2) / 5) end
                end,
            }
            local player =
            {
                getClass = function() return 22 end,
                getEquipment = function()
                    return
                    {
                        getItemAtSlot = function(_equipment, equipSlot)
                            queriedSlot = equipSlot
                        end,
                    }
                end,
                endEvent = function() end,
            }

            loadRepairer(env).onEventStarted(player, 'repairer', 'talkDefault')

            assert(queriedSlot == expectedEquipSlot,
                'repair row should resolve to its retail equipment category')
        end
    end)

    it('quotes the equipped catalog item at its catalog repair price', function()
        local calls = {}
        local queriedSlot
        local quotedItem =
        {
            itemId = 8011608,
            durability = 500,
            serverItemId = '8070451008989298689',
            quantity = 1,
            quality = 1,
            slot = 7,
        }
        local env =
        {
            bahamut =
            {
                inventoryLocation = { NORMAL = 0, CURRENCY = 99 },
                item = { GIL = 1000001 },
                gameMessage = { NOT_ENOUGH_GIL = 25065 },
                messageType = { SYSTEM = 0 },
            },
            getWorldMaster = function() return 'worldMaster' end,
            getItemData = function(itemId)
                assert(itemId == 8011608)
                return
                {
                    equipmentLevel = 30,
                    isRepairable = true,
                    durability = 1000,
                    npcRepairPrice = 90,
                }
            end,
            callClientFunction = function(_player, name, ...)
                local args = { ... }
                calls[#calls + 1] = { name = name, args = args }
                if name == 'talkWelcome' then return 1 end

                if name == 'selectItem' then return 2, 1 end

                if name == 'confirmRepairItem' then
                    quotedItem.serverItemId = '4'
                    quotedItem.durability = 900
                    quotedItem.slot = 2
                    return true
                end
            end,
        }
        local purchase = {}
        local player =
        {
            getClass = function() return 22 end,
            getEquipment = function()
                return
                {
                    getItemAtSlot = function(_equipment, equipSlot)
                        queriedSlot = equipSlot
                        return quotedItem
                    end,
                }
            end,
            getItemPackage = function(_player, packageId)
                if packageId == 99 then
                    return
                    {
                        hasItem = function(_package, itemId, amount)
                            purchase.gilChecked = { itemId = itemId, amount = amount }
                            return true
                        end,
                        removeItem = function(_package, itemId, amount)
                            purchase.gilRemoved = { itemId = itemId, amount = amount }
                        end,
                    }
                end

                if packageId == 0 then
                    return
                    {
                        repairItemAtSlotForGil = function(_package, slot, instance, itemId, quantity, quality, classId, equipSlot, condition, target, gil)
                            purchase.repairedSlot = slot
                            purchase.quote = { instance, itemId, quantity, quality, classId, equipSlot, condition, target, gil }
                        end,
                    }
                end
            end,
            sendGameMessage = function(_player, ...)
                purchase.gameMessage = { ... }
            end,
            endEvent = function() calls.ended = true end,
        }

        loadRepairer(env).onEventStarted(player, 'repairer', 'talkDefault')

        local confirm = findCall(calls, 'confirmRepairItem')
        assert(queriedSlot == 1, 'row 2 should resolve to the off-hand equipment slot')
        assert(confirm ~= nil, 'eligible equipped item should receive a repair quote')
        assert(confirm.args[2] == 90, 'the prompt should quote the catalog repair price')
        assert(confirm.args[3] == 8011608,
            'the quote should carry the server-resolved catalog item id')
        assert(confirm.args[4] == 1,
            'the quote should carry the retained presentation count')

        assert(purchase.repairedSlot == 7,
            'confirm should restore the normal-package slot behind the equipped row')
        assert(purchase.gilChecked ~= nil and purchase.gilChecked.itemId == 1000001 and
            purchase.gilChecked.amount == 90,
            'confirm should check the quoted price before settling')
        assert(purchase.gilRemoved == nil, 'repair intent must own its atomic gil purchase')
        assert(purchase.quote ~= nil and purchase.quote[1] == '8070451008989298689' and
            purchase.quote[2] == 8011608 and purchase.quote[3] == 1 and purchase.quote[4] == 1 and
            purchase.quote[5] == 22 and purchase.quote[6] == 1 and purchase.quote[7] == 500 and
            purchase.quote[8] == 1000 and purchase.quote[9] == 90,
            'confirmation should retain the exact instance, equipment and condition quote')
        assert(calls.ended == true, 'NPC repair should finish the generic event')
    end)

    it('repairs any repairable item at any level and quality', function()
        local specimens =
        {
            { itemId = 4020005, level = 1,  quality = 2, price = 1 },
            { itemId = 8031120, level = 14, quality = 1, price = 20 },
            { itemId = 8011608, level = 31, quality = 3, price = 97 },
            { itemId = 8070112, level = 50, quality = 4, price = 250 },
        }

        for _, specimen in ipairs(specimens) do
            local confirm
            local settled
            local env =
            {
                bahamut =
                {
                    inventoryLocation = { NORMAL = 0, CURRENCY = 99 },
                    item = { GIL = 1000001 },
                    gameMessage = { NOT_ENOUGH_GIL = 25065 },
                    messageType = { SYSTEM = 0 },
                },
                getWorldMaster = function() return 'worldMaster' end,
                getItemData = function(itemId)
                    assert(itemId == specimen.itemId)
                    return
                    {
                        equipmentLevel = specimen.level,
                        isRepairable = true,
                        durability = 1000,
                        npcRepairPrice = specimen.price,
                    }
                end,
                callClientFunction = function(_player, name, ...)
                    if name == 'talkWelcome' then return 1 end

                    if name == 'selectItem' then return 1, 1 end

                    if name == 'confirmRepairItem' then
                        confirm = { ... }
                        return true
                    end
                end,
            }
            local player =
            {
                getClass = function() return 22 end,
                getEquipment = function()
                    return
                    {
                        getItemAtSlot = function()
                            return
                            {
                                itemId = specimen.itemId,
                                durability = 500,
                                serverItemId = '8070451008989298689',
                                quantity = 1,
                                quality = specimen.quality,
                                slot = 3,
                            }
                        end,
                    }
                end,
                getItemPackage = function(_player, packageId)
                    if packageId == 99 then
                        return { hasItem = function() return true end }
                    end

                    return
                    {
                        repairItemAtSlotForGil = function(_package, ...)
                            settled = { ... }
                        end,
                    }
                end,
                sendGameMessage = function() end,
                endEvent = function() end,
            }

            loadRepairer(env).onEventStarted(player, 'repairer', 'talkDefault')

            assert(confirm ~= nil and confirm[2] == specimen.price and confirm[3] == specimen.itemId,
                'every repairable item should be quoted its own price')
            assert(settled ~= nil and settled[5] == specimen.quality and settled[10] == specimen.price,
                'the settlement should carry the quoted quality and price')
        end
    end)

    it('does not quote missing, stale, or ineligible equipment', function()
        local cases =
        {
            { item = nil,                                    itemData = nil },
            { item = { itemId = 8011608, durability = 500 }, itemData = nil },
            {
                item = { itemId = 8011608 },
                itemData = { equipmentLevel = 30, isRepairable = true, durability = 1000 },
            },
            {
                item = { itemId = 8011608, durability = 500 },
                itemData = { equipmentLevel = 30, isRepairable = false, durability = 1000 },
            },
            {
                item = { itemId = 8011608, durability = 500 },
                itemData = { equipmentLevel = 30, isRepairable = true, durability = 500 },
            },
        }

        for _, case in ipairs(cases) do
            local confirmCount = 0
            local env =
            {
                bahamut = { gameMessage = bahamut.gameMessage },
                getWorldMaster = function() return 'worldMaster' end,
                getItemData = function() return case.itemData end,
                callClientFunction = function(_player, name)
                    if name == 'talkWelcome' then return 1 end

                    if name == 'selectItem' then return 1, 1 end

                    if name == 'confirmRepairItem' then confirmCount = confirmCount + 1 end
                end,
            }
            local player =
            {
                getClass = function() return 22 end,
                getEquipment = function()
                    return { getItemAtSlot = function() return case.item end }
                end,
                endEvent = function() end,
            }

            loadRepairer(env).onEventStarted(player, 'repairer', 'talkDefault')

            assert(confirmCount == 0,
                'identity, metadata and condition should gate quotes')
        end
    end)

    it('settles nothing when the client declines the quote', function()
        local purchase = {}
        local env =
        {
            bahamut =
            {
                inventoryLocation = { NORMAL = 0, CURRENCY = 99 },
                item = { GIL = 1000001 },
                gameMessage = { NOT_ENOUGH_GIL = 25065 },
                messageType = { SYSTEM = 0 },
            },
            getWorldMaster = function() return 'worldMaster' end,
            getItemData = function()
                return { equipmentLevel = 30, isRepairable = true, durability = 1000, npcRepairPrice = 90 }
            end,
            callClientFunction = function(_player, name)
                if name == 'talkWelcome' then return 1 end

                if name == 'selectItem' then return 2, 1 end

                if name == 'confirmRepairItem' then return false end
            end,
        }
        local ended = false
        local player =
        {
            getClass = function() return 22 end,
            getEquipment = function()
                return
                {
                    getItemAtSlot = function()
                        return { itemId = 8011608, durability = 500, serverItemId = '8070451008989298689', quantity = 1, quality = 1, slot = 7 }
                    end,
                }
            end,
            getItemPackage = function()
                purchase.packageTouched = true
            end,
            endEvent = function() ended = true end,
        }

        loadRepairer(env).onEventStarted(player, 'repairer', 'talkDefault')

        assert(purchase.packageTouched == nil,
            'a declined quote should not reach currency or repair packages')
        assert(ended, 'a declined quote should still complete generic cleanup')
    end)

    it('keeps the item when the purse cannot cover the tariff', function()
        local purchase = {}
        local env =
        {
            bahamut =
            {
                inventoryLocation = { NORMAL = 0, CURRENCY = 99 },
                item = { GIL = 1000001 },
                gameMessage = { NOT_ENOUGH_GIL = 25065 },
                messageType = { SYSTEM = 0 },
            },
            getWorldMaster = function() return 'worldMaster' end,
            getItemData = function()
                return { equipmentLevel = 30, isRepairable = true, durability = 1000, npcRepairPrice = 90 }
            end,
            callClientFunction = function(_player, name)
                if name == 'talkWelcome' then return 1 end

                if name == 'selectItem' then return 2, 1 end

                if name == 'confirmRepairItem' then return true end
            end,
        }
        local ended = false
        local player =
        {
            getClass = function() return 22 end,
            getEquipment = function()
                return
                {
                    getItemAtSlot = function()
                        return { itemId = 8011608, durability = 500, serverItemId = '8070451008989298689', quantity = 1, quality = 1, slot = 7 }
                    end,
                }
            end,
            getItemPackage = function(_player, packageId)
                if packageId == 99 then
                    return
                    {
                        hasItem = function() return false end,
                        removeItem = function()
                            purchase.gilRemoved = true
                        end,
                    }
                end

                if packageId == 0 then
                    return
                    {
                        repairItemAtSlotForGil = function()
                            purchase.repaired = true
                        end,
                    }
                end
            end,
            sendGameMessage = function(_player, ...)
                purchase.gameMessage = { ... }
            end,
            endEvent = function() ended = true end,
        }

        loadRepairer(env).onEventStarted(player, 'repairer', 'talkDefault')

        local toldNoGil = false
        for _, value in ipairs(purchase.gameMessage or {}) do
            if value == 25065 then toldNoGil = true end
        end

        assert(toldNoGil, 'an empty purse should surface the not-enough-gil message')
        assert(purchase.repaired == nil,
            'an empty purse should not restore the item')
        assert(purchase.gilRemoved == nil,
            'an empty purse should not deduct currency')
        assert(ended, 'an empty purse should still complete generic cleanup')
    end)

    it('does not settle equipment without a package slot', function()
        local purchase = {}
        local env =
        {
            bahamut =
            {
                inventoryLocation = { NORMAL = 0, CURRENCY = 99 },
                item = { GIL = 1000001 },
                gameMessage = { NOT_ENOUGH_GIL = 25065 },
                messageType = { SYSTEM = 0 },
            },
            getWorldMaster = function() return 'worldMaster' end,
            getItemData = function()
                return { equipmentLevel = 30, isRepairable = true, durability = 1000, npcRepairPrice = 90 }
            end,
            callClientFunction = function(_player, name)
                if name == 'talkWelcome' then return 1 end

                if name == 'selectItem' then return 2, 1 end

                if name == 'confirmRepairItem' then return true end
            end,
        }
        local ended = false
        local player =
        {
            getClass = function() return 22 end,
            getEquipment = function()
                return
                {
                    getItemAtSlot = function()
                        return { itemId = 8011608, durability = 500 }
                    end,
                }
            end,
            getItemPackage = function()
                purchase.packageTouched = true
            end,
            endEvent = function() ended = true end,
        }

        loadRepairer(env).onEventStarted(player, 'repairer', 'talkDefault')

        assert(purchase.packageTouched == nil,
            'equipment without slot identity should not reach currency or repair packages')
        assert(ended, 'a slotless quote should still complete generic cleanup')
    end)

    -- Returns the five condition arguments the script passed for each page.
    local function menuConditions(equipped, catalog)
        local pages = {}
        local env =
        {
            getItemData = function(itemId) return catalog[itemId] end,
            callClientFunction = function(_player, name, ...)
                if name == 'talkWelcome' then return 1 end

                if name == 'selectItem' then
                    assert(select('#', ...) == 8, 'selectItem should carry eight arguments')
                    local args = { ... }
                    assert(args[1] == nil and args[2] == #pages + 1 and args[3] == 4)
                    pages[#pages + 1] = { args[4], args[5], args[6], args[7], args[8] }
                    if #pages < 3 then return nil, #pages + 1 end

                    return nil, nil, nil
                end
            end,
        }
        env.select = select
        local player =
        {
            getEquipment = function()
                return { getItemAtSlot = function(_equipment, equipSlot) return equipped[equipSlot] end }
            end,
            endEvent = function() end,
        }

        loadRepairer(env).onEventStarted(player, 'repairer', 'talkDefault')
        return pages
    end

    it('shows each answer the condition of its own equipment slot', function()
        -- Equipment slots in menu row order, each at a different condition.
        local equipSlots = { 0, 1, 8, 10, 13, 15, 12, 14, 16, 17, 19, 21, 22 }
        local equipped = {}
        for row, equipSlot in ipairs(equipSlots) do
            equipped[equipSlot] = { itemId = 1, durability = row * 70 }
        end

        local pages = menuConditions(equipped, { [1] = { durability = 1000, isRepairable = true } })

        assert(#pages == 3)
        assert(table.concat(pages[1], ',') == '-1,-1,7,14,21', table.concat(pages[1], ','))
        assert(table.concat(pages[2], ',') == '28,35,42,49,56', table.concat(pages[2], ','))
        assert(table.concat(pages[3], ',') == '63,70,77,84,91', table.concat(pages[3], ','))
    end)

    it('marks empty slots and reports equipped gear that cannot be repaired', function()
        local catalog =
        {
            [1] = { durability = 3000, isRepairable = true },
            [2] = { durability = 1000, isRepairable = false },
            [3] = { durability = 0, isRepairable = false },
        }
        local equipped =
        {
            [0]  = { itemId = 1, durability = 2999 }, -- main hand, rounds down
            [8]  = { itemId = 1, durability = 0 },    -- head, broken
            [10] = { itemId = 2, durability = 250 },  -- body, not repairable
            [13] = { itemId = 3, durability = 0 },    -- hands, never wears
            [15] = { itemId = 3 },                    -- waist, no durability
            [12] = { itemId = 1, durability = 3500 }, -- legs, above maximum
        }

        local pages = menuConditions(equipped, catalog)

        assert(table.concat(pages[1], ',') == '-1,-1,99,-1,0', table.concat(pages[1], ','))
        assert(table.concat(pages[2], ',') == '25,100,100,100,-1', table.concat(pages[2], ','))
        assert(table.concat(pages[3], ',') == '-1,-1,-1,-1,-1', table.concat(pages[3], ','))
    end)

    -- Item 1 is repairable and item 2 is not. Returns the ordered client calls.
    local function refusalCalls(row, equipped)
        local calls = {}
        local catalog =
        {
            [1] = { durability = 1000, isRepairable = true, npcRepairPrice = 90 },
            [2] = { durability = 1000, isRepairable = false },
        }
        local env =
        {
            bahamut =
            {
                inventoryLocation = { CURRENCY = 99 },
                gameMessage = bahamut.gameMessage,
                messageType = { SYSTEM = 0 },
            },
            getWorldMaster = function() return 'worldMaster' end,
            getItemData = function(itemId) return catalog[itemId] end,
            callClientFunction = function(_player, name, ...)
                calls[#calls + 1] = { name = name, args = { ... } }
                if name == 'talkWelcome' then return 1 end

                if name == 'selectItem' then return row, 1 end
            end,
        }
        env.select = select
        local player =
        {
            getClass = function() return 22 end,
            getEquipment = function()
                return { getItemAtSlot = function(_equipment, equipSlot) return equipped[equipSlot] end }
            end,
            getItemPackage = function()
                return
                {
                    hasItem = function() return true end,
                    getItemCount = function() return 500 end,
                }
            end,
            endEvent = function() end,
        }

        loadRepairer(env).onEventStarted(player, 'repairer', 'talkDefault')

        local names = {}
        for _, call in ipairs(calls) do
            names[#names + 1] = call.name
        end

        return table.concat(names, ','), findCall(calls, 'say')
    end

    local function gear(itemId, durability, slot)
        return
        {
            itemId = itemId,
            durability = durability,
            slot = slot,
            serverItemId = tostring(slot),
            quantity = 1,
            quality = 1,
        }
    end

    local REFUSED = 'talkWelcome,selectItem,say,finishTalkTurn'
    local SILENT = 'talkWelcome,selectItem,finishTalkTurn'

    it('has the repairer refuse a chosen item that cannot be repaired', function()
        for _, durability in ipairs({ 250, 1000 }) do
            local order, say = refusalCalls(4, { [10] = gear(2, durability, 1) })

            assert(order == REFUSED, order)
            assert(#say.args == 3 and say.args[1] == 'worldMaster' and say.args[2] == 40213 and
                say.args[3] == 0, 'the repairer should say the worldMaster refusal row')
        end
    end)

    it('adds no line for an empty slot', function()
        local emptyOrder = refusalCalls(4, {})

        assert(emptyOrder == SILENT, emptyOrder)
    end)

    it('tells the player a full repairable item needs no repairs', function()
        local order, say = refusalCalls(4, { [10] = gear(1, 1000, 1) })

        assert(order == REFUSED, order)
        assert(say.args[2] == 40214 and say.args[3] == 0)
    end)

    it('refuses once when repair-all finds only unrepairable damage', function()
        local order, say = refusalCalls(-1,
            {
                [0] = gear(1, 1000, 1),
                [8] = gear(2, 250, 2),
                [10] = gear(2, 0, 3),
            })

        assert(order == REFUSED, order)
        assert(say.args[2] == 40213)
    end)

    it('keeps repair-all quiet when nothing unrepairable is damaged', function()
        local order = refusalCalls(-1, { [0] = gear(1, 1000, 1), [8] = gear(2, 1000, 2) })

        assert(order == SILENT, order)
    end)

    it('keeps repair-all to the quote when something is eligible', function()
        local order = refusalCalls(-1, { [0] = gear(1, 500, 1), [8] = gear(2, 250, 2) })

        assert(order == 'talkWelcome,selectItem,askRestrictChoices,finishTalkTurn', order)
    end)

    it('preserves paging before generic cleanup', function()
        local selectedPages = {}
        local selectCalls = 0
        local finished = false
        local env =
        {
            getItemData = function() return nil end,
            callClientFunction = function(_player, name, _target, page)
                if name == 'talkWelcome' then return 1 end

                if name == 'selectItem' then
                    selectCalls = selectCalls + 1
                    selectedPages[#selectedPages + 1] = page
                    if selectCalls == 1 then return nil, 2 end

                    return 4, 2
                end

                if name == 'finishTalkTurn' then finished = true end
            end,
        }
        local ended = false
        local player =
        {
            getClass = function() return 22 end,
            getEquipment = function()
                return { getItemAtSlot = function() return nil end }
            end,
            endEvent = function() ended = true end,
        }

        loadRepairer(env).onEventStarted(player, 'repairer', 'talkDefault')

        assert(#selectedPages == 2 and selectedPages[1] == 1 and selectedPages[2] == 2,
            'NPC selection should continue on the page returned by the client')
        assert(finished and ended, 'paged selection should complete generic cleanup')
    end)

    it('routes repairer facility selection through the shared purchase helper', function()
        local purchase
        local finished = false
        local ended = false
        local env =
        {
            bahamut =
            {
                crafting =
                {
                    purchase = function(...)
                        purchase = { ... }
                        return false
                    end,
                },
            },
            callClientFunction = function(_player, name)
                if name == 'talkWelcome' then return 2 end

                if name == 'finishTalkTurn' then finished = true end
            end,
        }
        local player = { endEvent = function() ended = true end }
        local npc = 'repairer'

        loadRepairer(env).onEventStarted(player, npc, 'talkDefault')

        assert(purchase ~= nil and purchase[1] == player and purchase[2] == npc and
            purchase[3] == 1,
            'the repairer facility option should use the shared tier-one purchase flow')
        assert(finished and ended,
            'the shared facility path should still complete generic cleanup')
    end)

    local function runRepairAll(gil, answer, options)
        options = options or {}
        local log = { prompts = {}, batches = {}, singles = 0, messages = 0, finished = 0 }
        -- Waist, main hand and head, in neither slot nor menu order.
        local prices = { [8090608] = 23, [4030013] = 85, [8011608] = 90 }
        local items = options.items or
            {
                [15] = { itemId = 8090608, slot = 3 },
                [0]  = { itemId = 4030013, slot = 1 },
                [8]  = { itemId = 8011608, slot = 2 },
            }
        local env =
        {
            bahamut =
            {
                inventoryLocation = { NORMAL = 0, CURRENCY = 99 },
                gameMessage = { NOT_ENOUGH_GIL = 25065 },
                messageType = { SYSTEM = 0 },
            },
            getWorldMaster = function() return 'worldMaster' end,
            getItemData = function(itemId)
                return { isRepairable = true, durability = 1000, npcRepairPrice = prices[itemId] }
            end,
            callClientFunction = function(_player, name, ...)
                if name == 'talkWelcome' then return 1 end

                if name == 'selectItem' then return -1 end

                if name == 'finishTalkTurn' then log.finished = log.finished + 1 end

                if name == 'askRestrictChoices' then
                    log.prompts[#log.prompts + 1] = { ... }
                    return answer
                end

                assert(name ~= 'confirmRepairItem', 'repair-all should not ask per item')
            end,
        }
        local player =
        {
            getClass = function() return 22 end,
            getEquipment = function()
                return
                {
                    getItemAtSlot = function(_equipment, equipSlot)
                        local item = items[equipSlot]
                        if item == nil then return nil end

                        return
                        {
                            itemId = item.itemId,
                            slot = item.slot,
                            durability = item.durability or 500,
                            serverItemId = tostring(item.slot),
                            quantity = 1,
                            quality = 1,
                        }
                    end,
                }
            end,
            getItemPackage = function(_player, packageId)
                if packageId == 99 then
                    return
                    {
                        hasItem = function(_package, _itemId, amount) return gil >= amount end,
                        getItemCount = function() return gil end,
                    }
                end

                return
                {
                    repairItemAtSlotForGil = function() log.singles = log.singles + 1 end,
                    repairItemsForGil = function(_package, ...)
                        log.batches[#log.batches + 1] = { ... }
                    end,
                }
            end,
            sendGameMessage = function() log.messages = log.messages + 1 end,
            endEvent = function() end,
        }

        loadRepairer(env).onEventStarted(player, 'repairer', 'talkDefault')
        return log
    end

    it('asks one repair-all question quoting the summed price and the gil held', function()
        local log = runRepairAll(300, 5)

        assert(#log.prompts == 1, 'repair-all should ask once')
        local prompt = log.prompts[1]
        assert(#prompt == 9 and prompt[1] == 'repairer' and prompt[2] == 9)
        assert(prompt[3] == false and prompt[4] == false and prompt[5] == false and
            prompt[6] == true and prompt[7] == true,
            'only rows 13 and 14 should be offered')
        assert(prompt[8] == 198 and prompt[9] == 300)
    end)

    it('repairs every item with one native purchase', function()
        local log = runRepairAll(198, 5)

        assert(#log.batches == 1 and log.singles == 0 and log.messages == 0 and log.finished == 1)
        local batch = log.batches[1]
        assert(#batch == 30, 'ten values for each of the three items')
        assert(batch[1] == 1 and batch[11] == 2 and batch[21] == 3, 'menu row order')
        assert(batch[10] == 85 and batch[20] == 90 and batch[30] == 23, 'each price is carried')
    end)

    it('repairs nothing unless the repair-all answer is chosen', function()
        for _, answer in ipairs({ 4, 0 }) do
            local log = runRepairAll(198, answer)

            assert(#log.prompts == 1 and #log.batches == 0 and log.singles == 0 and log.finished == 1)
        end
    end)

    it('refuses repair-all before any prompt when the total is unaffordable', function()
        -- One gil short of the summed price, though any single item is affordable.
        local log = runRepairAll(197, 5)

        assert(#log.prompts == 0 and #log.batches == 0, 'a short purse must not repair partially')
        assert(log.messages == 1 and log.finished == 1)
    end)

    it('asks nothing when no equipped item is eligible', function()
        local log = runRepairAll(198, 5, { items = { [8] = { itemId = 8011608, slot = 2, durability = 1000 } } })

        assert(#log.prompts == 0 and #log.batches == 0 and log.messages == 0 and log.finished == 1)
    end)
end)
