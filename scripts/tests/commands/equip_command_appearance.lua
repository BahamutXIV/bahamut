-----------------------------------
-- Spec: Equip Command
-----------------------------------

describe('equip command', function()
    local commandObject

    setup(function()
        commandObject = dofile('scripts/commands/client/EquipCommand.lua')
    end)

    it('forwards equip callbacks to the runtime contract', function()
        local item = { itemPackage = 0, slot = 4 }
        local calls = {}
        local player =
        {
            changeEquipment = function(_self, slot, packageId, itemSlot)
                calls[#calls + 1] =
                {
                    name = 'change', slot = slot, packageId = packageId, itemSlot = itemSlot,
                }
            end,
            endEvent = function()
                calls[#calls + 1] = { name = 'end' }
            end,
        }

        commandObject.onEventStarted(player, nil, nil, item, nil, nil, nil, nil, nil, nil, nil, 1, nil)

        assert(calls[1].name == 'change' and calls[1].slot == 0
            and calls[1].packageId == 0 and calls[1].itemSlot == 4)
        assert(calls[2].name == 'end')
    end)

    it('forwards nil to unequip', function()
        local slot
        local value = true
        local player =
        {
            changeEquipment = function(_self, changedSlot, changedValue)
                slot = changedSlot
                value = changedValue
            end,
            endEvent = function() end,
        }

        commandObject.onEventStarted(player, nil, nil, nil, nil, nil, nil, nil, nil, nil, nil, 13, nil)

        assert(slot == 12 and value == nil)
    end)
end)
