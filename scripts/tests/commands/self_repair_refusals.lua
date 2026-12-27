-----------------------------------
-- Spec: Self Repair Refusals
-----------------------------------

require('scripts/enum/inventory_location')

describe('Self repair refusals', function()
    local material = 10001006

    local function run(path, itemData, durability, materialCount, classId, level)
        local env = setmetatable({}, { __index = _G })
        env.bahamut = setmetatable({ crafting = {} }, { __index = bahamut })
        env.getItemData = function() return itemData end
        env.getWorldMaster = function() return 'worldMaster' end
        local function load(file)
            local chunk, err = loadfile(file)
            assert(chunk, err)
            setfenv(chunk, env)
            return chunk()
        end
        load('scripts/globals/crafting/self_repair.lua')
        local command = load(path)

        local rec = { rows = {}, raw = 0, repaired = 0, ended = 0 }
        local package =
        {
            getItemAtSlot = function() return { itemId = 6020004, durability = durability } end,
            getItemCount = function(_self, itemId, quality)
                return itemId == material and quality == 1 and materialCount or 0
            end,
            repairItemAtSlot = function() rec.repaired = rec.repaired + 1 end,
        }
        local player =
        {
            actorId = 0x100,
            getItemPackage = function() return package end,
            getClass = function() return classId or 29 end,
            getClassLevel = function(_self, asked)
                return asked == 29 and (level or 50) or 0
            end,
            sendGameMessage = function(_self, ...)
                for _, value in ipairs({ ... }) do
                    if type(value) == 'number' and value > 40000 then rec.rows[#rec.rows + 1] = value end
                end
            end,
            sendMessage = function() rec.raw = rec.raw + 1 end,
            endEvent = function() rec.ended = rec.ended + 1 end,
        }
        local reference = { actorId = 0x100, itemPackage = bahamut.inventoryLocation.NORMAL, slot = 0 }
        command.onEventStarted(player, { actorId = 0xA0F00000 + bahamut.command.CRAFT_22013 },
            'commandForced', nil, reference)
        return rec
    end

    local repairable =
    {
        isRepairable = true,
        durability = 1000,
        repairItem = material,
        repairItemQuantity = 2,
        repairSkill = 29,
        repairLevel = 20,
    }

    -- Command 22013 resolves to CraftCommand. RepairCommand shares the refusal rows.
    for _, name in ipairs({ 'CraftCommand', 'RepairCommand' }) do
        local path = 'scripts/commands/client/' .. name .. '.lua'

        it(name .. ' reports each refusal with its client row', function()
            for _, case in ipairs(
                {
                    { { isRepairable = false, durability = 1000 }, 500,  2, 40213 },
                    { repairable,                                  1000, 2, 40214 },
                    { repairable,                                  500,  1, 40241 },
                }) do
                local rec = run(path, case[1], case[2], case[3])
                assert(#rec.rows == 1 and rec.rows[1] == case[4],
                    'expected row ' .. case[4] .. ', got ' .. tostring(rec.rows[1]))
                assert(rec.raw == 0 and rec.repaired == 0 and rec.ended == 1,
                    'a refusal sends no raw text, repairs nothing and ends the event once')
            end
        end)

        it(name .. ' refuses a wrong class or a low level and repairs nothing', function()
            for _, case in ipairs({ { 30, 50, 40223 }, { 29, 19, 40212 } }) do
                local rec = run(path, repairable, 500, 2, case[1], case[2])
                assert(#rec.rows == 1 and rec.rows[1] == case[3],
                    'expected row ' .. case[3] .. ', got ' .. tostring(rec.rows[1]))
                assert(rec.raw == 0 and rec.repaired == 0 and rec.ended == 1)
            end

            local rec = run(path, repairable, 500, 2, 29, 20)
            assert(#rec.rows == 0 and rec.repaired == 1, 'the exact repair level qualifies')
        end)

        it(name .. ' repairs a damaged item with its materials', function()
            local rec = run(path, repairable, 500, 2)
            assert(#rec.rows == 0 and rec.repaired == 1 and rec.ended == 1)
        end)
    end
end)
