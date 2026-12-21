-----------------------------------
-- Spec: Loot Package Alias Commands
-----------------------------------

dofile('scripts/enum/game_message.lua')

describe('normal loot Move and Waste commands', function()
    local LOOT, MELD, NORMAL = 4, 5, 0

    local function loadCommand(name, env)
        local aliasChunk = assert(loadfile('scripts/utils/loot_package.lua'))
        setfenv(aliasChunk, env)
        aliasChunk()
        local chunk = assert(loadfile('scripts/commands/client/' .. name .. '.lua'))
        setfenv(chunk, env)
        return chunk()
    end

    local function makePackage(items)
        local pkg = { capacity = 10, items = items, removed = {}, added = {} }
        function pkg:getItemAtSlot(slot) return self.items[slot] end
        -- Like the native binding, removes one unit unless a quantity is given.
        function pkg:removeItemAtSlot(slot, quantity)
            quantity = quantity or 1
            table.insert(self.removed, slot)
            local item = self.items[slot]
            if item ~= nil then
                item.quantity = item.quantity - quantity
                if item.quantity <= 0 then
                    self.items[slot] = nil
                end
            end
        end
        function pkg:addItem(itemId, quantity, quality)
            table.insert(self.added, { itemId, quantity, quality })
            return 0
        end
        return pkg
    end

    local function setup()
        local packages =
        {
            [LOOT] = makePackage({ [2] = { slot = 2, itemId = 5001, quantity = 1, quality = 1 } }),
            [MELD] = makePackage({ [2] = { slot = 2, itemId = 9999, quantity = 1, quality = 1 } }),
            [NORMAL] = makePackage({}),
        }
        local ended = 0
        local player =
        {
            getItemPackage = function(_self, id) return packages[id] end,
            sendGameMessage = function() end,
            endEvent = function() ended = ended + 1 end,
        }
        local env =
        {
            pairs = pairs,
            ipairs = ipairs,
            tostring = tostring,
            type = type,
            getWorldMaster = function() return nil end,
            bahamut =
            {
                inventoryLocation = { NORMAL = NORMAL, LOOT = LOOT, MELD_REQUEST = MELD },
                messageType = { SYSTEM = 0 },
                gameMessage = bahamut.gameMessage,
            },
        }
        return player, packages, env, function() return ended end
    end

    it('wastes the referenced loot slot through package ' .. LOOT, function()
        local player, packages, env, ended = setup()
        local command = loadCommand('ItemWasteCommand', env)
        command.onEventStarted(player, nil, 'commandRequest', { itemPackage = LOOT, slot = 2 })
        assert(packages[LOOT].items[2] == nil)
        assert(#packages[MELD].removed == 0 and packages[MELD].items[2] ~= nil)
        assert(ended() == 1)
    end)

    it('keeps Get All taking every loot slot without a reference', function()
        local player, packages, env = setup()
        local command = loadCommand('ItemMovePackageCommand', env)
        command.onEventStarted(player, nil, 'commandRequest', nil)
        assert(#packages[NORMAL].added == 1 and packages[LOOT].items[2] == nil)
        assert(packages[MELD].items[2] ~= nil)
    end)

    it('leaves other packages alone for Move', function()
        local player, packages, env = setup()
        local command = loadCommand('ItemMovePackageCommand', env)
        command.onEventStarted(player, nil, 'commandRequest', { itemPackage = NORMAL, slot = 2 })
        assert(#packages[NORMAL].added == 0 and packages[LOOT].items[2] ~= nil)
    end)
end)
