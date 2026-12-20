-----------------------------------
-- Spec: Keyed coffer open dialog
-----------------------------------

dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')

describe('keyed coffer open dialog', function()
    local entity = dofile('scripts/actor_templates/object/treasurebox/PublicTreasureBox.lua')

    local function interact(reply, hasKey, triggerName)
        local calls = {}
        local npc = { openWorldCofferKeyItemId = 10011138 }
        local player =
        {
            getItemPackage = function(_, location)
                assert(location == bahamut.inventoryLocation.NORMAL)
                return
                {
                    hasItem = function(_, itemId, quantity)
                        assert(itemId == npc.openWorldCofferKeyItemId and quantity == 1)
                        return hasKey
                    end,
                }
            end,
            openWorldCoffer = function(_, ...)
                assert(select('#', ...) == 0)
                calls[#calls + 1] = 'open'
                return true
            end,
            openGuildleveBonusChest = function()
                error('public coffers cannot enter the guildleve handler')
            end,
            sendGameMessage = function(self, sender, message, messageType)
                assert(sender == getWorldMaster())
                assert(message == bahamut.gameMessage.M25_UNABLE_COMPLETE_TRANSACTION_25084)
                assert(messageType == bahamut.messageType.SYSTEM)
                calls[#calls + 1] = 'refuse'
            end,
            endEvent = function()
                calls[#calls + 1] = 'end'
            end,
        }

        local saved = _G.callClientFunction
        local savedWorldMaster = _G.getWorldMaster
        local worldMaster = {}
        _G.getWorldMaster = function() return worldMaster end
        _G.callClientFunction = function(actualPlayer, functionName, ...)
            assert(actualPlayer == player and functionName == 'askUseKey')
            assert(select('#', ...) == 2)
            local keyItemId, quantity = ...
            assert(keyItemId == npc.openWorldCofferKeyItemId and quantity == 1)
            calls[#calls + 1] = 'prompt'
            return reply
        end
        local ok, err = pcall(entity.onEventStarted, player, npc, triggerName or 'talkDefault')
        _G.callClientFunction = saved
        _G.getWorldMaster = savedWorldMaster
        assert(ok, err)
        return table.concat(calls, ',')
    end

    it('initializes both superclass gates as false and both common counts as zero', function()
        local gate1, gate2, count1, count2 = entity.init({})
        assert(gate1 == false and gate2 == false and count1 == 0 and count2 == 0)
    end)

    it('sends the key id and quantity and opens exactly once for numeric Yes', function()
        assert(interact(1, true) == 'prompt,open,end')
    end)

    it('ends without opening for No or any other non-Yes result', function()
        for _, reply in ipairs({ 2, 0, -1, true, false, '1' }) do
            assert(interact(reply, true) == 'prompt,end')
        end

        assert(interact(nil, true) == 'prompt,end')
    end)

    it('refuses a missing key without prompting or attempting an open', function()
        assert(interact(1, false) == 'refuse,end')
    end)

    it('ends notice events without opening', function()
        assert(interact(1, true, 'noticeEvent') == 'end')
    end)
end)
