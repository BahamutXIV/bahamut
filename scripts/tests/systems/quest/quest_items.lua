-----------------------------------
-- Spec: Quest Items
-----------------------------------

describe('bahamut.questItems key item helpers', function()
    local itemId = 1000100

    setup(function()
        dofile('scripts/enum/inventory_location.lua')
        dofile('scripts/enum/inv_error.lua')
        dofile('scripts/enum/game_message.lua')
        dofile('scripts/enum/message_type.lua')
        dofile('scripts/globals/interaction/quest_items.lua')
    end)

    local function makePlayer(held, addResult)
        local rec = { adds = {}, messages = {} }
        local keyItems =
        {
            hasItem = function(_self, id) return held[id] == true end,
            addItem = function(_self, id, quantity, quality)
                table.insert(rec.adds, { id = id, quantity = quantity, quality = quality })
                if addResult == bahamut.invError.SUCCESS then held[id] = true end

                return addResult
            end,
        }
        rec.player =
        {
            getItemPackage = function(_self, location)
                assert(location == bahamut.inventoryLocation.KEYITEMS, 'key items live in the key item package')
                return keyItems
            end,
            sendGameMessage = function(_self, _sender, message, messageType, id)
                table.insert(rec.messages, { message = message, messageType = messageType, id = id })
            end,
        }
        getWorldMaster = function() return 'worldMaster' end
        return rec
    end

    it('has reports whether the key item package holds the item', function()
        local rec = makePlayer({ [itemId] = true }, bahamut.invError.SUCCESS)
        assert(bahamut.questItems.has(rec.player, itemId) == true, 'a held key item should be reported')
        assert(bahamut.questItems.has(rec.player, itemId + 1) == false, 'a missing key item should not be reported')
    end)

    it('giveKeyItem returns true and stays silent when the item is held', function()
        local rec = makePlayer({ [itemId] = true }, bahamut.invError.SUCCESS)
        assert(bahamut.questItems.giveKeyItem(rec.player, itemId) == true, 'a held item should count as given')
        assert(#rec.adds == 0 and #rec.messages == 0, 'a held item should not be added or announced')
    end)

    it('giveKeyItem adds a missing item once and announces it', function()
        local rec = makePlayer({}, bahamut.invError.SUCCESS)
        assert(bahamut.questItems.giveKeyItem(rec.player, itemId) == true, 'a missing item should be given')
        assert(#rec.adds == 1 and rec.adds[1].id == itemId and rec.adds[1].quantity == 1 and rec.adds[1].quality == 1,
            'the item should be added once at quantity 1, quality 1')
        assert(#rec.messages == 1 and rec.messages[1].message == bahamut.gameMessage.OBTAIN_KEY_ITEM
            and rec.messages[1].id == itemId, 'the new item should be announced')
        assert(bahamut.questItems.giveKeyItem(rec.player, itemId) == true and #rec.adds == 1 and #rec.messages == 1,
            'a repeat call should not add or announce again')
    end)

    it('giveKeyItem returns false without a message when the package rejects the item', function()
        local rec = makePlayer({}, bahamut.invError.FULL)
        assert(bahamut.questItems.giveKeyItem(rec.player, itemId) == false, 'a rejected add should report failure')
        assert(#rec.messages == 0, 'a rejected add should not be announced')
    end)
end)
