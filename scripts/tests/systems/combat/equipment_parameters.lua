-----------------------------------
-- Spec: Equipment parameter projection
-----------------------------------

describe('equipment parameter projection', function()
    local projection

    setup(function()
        dofile('scripts/enum/equipment.lua')
        dofile('scripts/globals/equipment_parameters.lua')
        projection = bahamut.equipmentParameters
    end)

    it('returns one when the item is absent or not above the skill level', function()
        assert(projection.calculateLevelAdjust(10, nil) == 1)
        assert(projection.calculateLevelAdjust(10, 10) == 1)
        assert(projection.calculateLevelAdjust(10, 9) == 1)
    end)

    it('uses every recovered item-level band and caps the gap at seven', function()
        local bands =
        {
            { itemLevel = 31, expected = { 0.7, 0.6, 0.5, 0.4, 0.3, 0.2, 0.1 } },
            { itemLevel = 30, expected = { 0.9, 0.8, 0.7, 0.6, 0.5, 0.4, 0.3 } },
            { itemLevel = 10, expected = { 0.9, 0.85, 0.8, 0.75, 0.7, 0.6, 0.5 } },
        }

        for _, band in ipairs(bands) do
            for gap, expected in ipairs(band.expected) do
                assert(
                    projection.calculateLevelAdjust(band.itemLevel - gap, band.itemLevel) == expected,
                    'unexpected level factor for item ' .. band.itemLevel .. ' and gap ' .. gap)
            end
        end

        assert(projection.calculateLevelAdjust(1, 50) == 0.1)
        assert(projection.calculateLevelAdjust(1, 20) == 0.3)
        assert(projection.calculateLevelAdjust(0, 8) == 0.5)
    end)

    it('normalizes main quality only for normal items', function()
        assert(projection.normalizeMainQuality(true, 0) == 1)
        assert(projection.normalizeMainQuality(true, 1) == 1)
        assert(projection.normalizeMainQuality(true, 3) == 3)
        assert(projection.normalizeMainQuality(false, 3) == -1)
    end)

    it('normalizes all three sub qualities from the first entry', function()
        local first, second, third = projection.normalizeSubQuality(true, 0, 7, 9)
        assert(first == 1 and second == 1 and third == 1)

        first, second, third = projection.normalizeSubQuality(true, 2, 7, 9)
        assert(first == 2 and second == 7 and third == 9)

        first, second, third = projection.normalizeSubQuality(false, 2, 7, 9)
        assert(first == -1 and second == -1 and third == -1)
    end)

    it('rejects incomplete parameter columns without inventing defaults', function()
        local parameterIds, parameterValues = projection.combine(
            3900000,
            1,
            { 10, 20, 30, 40, 50, 60, 70 },
            { 1, 2, 3, 4, 5, 6, 7 })

        assert(parameterIds == nil and parameterValues == nil)
    end)

    it('returns no parameters outside the recovered equipment range', function()
        local sourceIds = { 10, 20, 30, 40, 50, 60, 70, 80 }
        local sourceValues = { 1, 2, 3, 4, 5, 6, 7, 8 }

        local belowIds = projection.combine(3899999, 2, sourceIds, sourceValues)
        local aboveIds = projection.combine(10000000, 2, sourceIds, sourceValues)

        assert(#belowIds == 0)
        assert(#aboveIds == 0)
    end)

    it('includes both recovered equipment-range boundaries', function()
        local sourceIds = { 10, -1, -1, -1, -1, -1, -1, -1 }
        local sourceValues = { 1, 0, 0, 0, 0, 0, 0, 0 }

        local lowerIds = projection.combine(3900000, 1, sourceIds, sourceValues)
        local upperIds = projection.combine(9999999, 1, sourceIds, sourceValues)

        assert(#lowerIds == 1 and lowerIds[1] == 10)
        assert(#upperIds == 1 and upperIds[1] == 10)
    end)

    it('emits base then quality then six append pairs in sheet order', function()
        local parameterIds, parameterValues = projection.combine(
            3900000,
            2,
            { 10, 20, 30, 40, 50, 60, 70, 80 },
            { 1, 2, 3, 4, 5, 6, 7, 8 })

        assert(#parameterIds == 8 and #parameterValues == 8)
        for index = 1, 8 do
            assert(parameterIds[index] == index * 10)
            assert(parameterValues[index] == index)
        end
    end)

    it('skips minus-one base and append ids but not the quality pair', function()
        local parameterIds, parameterValues = projection.combine(
            3900000,
            2,
            { -1, -1, -1, 40, -1, -1, -1, -1 },
            { 9, 2, 3, 4, 5, 6, 7, 8 })

        assert(#parameterIds == 2 and #parameterValues == 2)
        assert(parameterIds[1] == -1 and parameterValues[1] == 2)
        assert(parameterIds[2] == 40 and parameterValues[2] == 4)
    end)

    it('gates the quality pair on normalized main quality', function()
        local sourceIds = { 10, 20, -1, -1, -1, -1, -1, -1 }
        local sourceValues = { 1, 2, 0, 0, 0, 0, 0, 0 }

        local normalIds = projection.combine(3900000, 1, sourceIds, sourceValues)
        local qualityIds = projection.combine(3900000, 2, sourceIds, sourceValues)

        assert(#normalIds == 1 and normalIds[1] == 10)
        assert(#qualityIds == 2 and qualityIds[2] == 20)
    end)

    it('combines append duplicates into the first existing value only', function()
        local parameterIds, parameterValues = projection.combine(
            3900000,
            2,
            { 10, 10, 10, 20, 10, -1, -1, -1 },
            { 1, 2, 3, 4, 5, 0, 0, 0 })

        assert(#parameterIds == 3)
        assert(parameterIds[1] == 10 and parameterValues[1] == 9)
        assert(parameterIds[2] == 10 and parameterValues[2] == 2)
        assert(parameterIds[3] == 20 and parameterValues[3] == 4)
        assert(projection.getParameterValue(parameterIds, parameterValues, 10) == 9)
    end)

    it('does not round, sort, or clamp combined values', function()
        local parameterIds, parameterValues = projection.combine(
            3900000,
            1,
            { 20, -1, 10, 20, -1, -1, -1, -1 },
            { -1.25, 0, 0.5, 0.75, 0, 0, 0, 0 })

        assert(parameterIds[1] == 20 and parameterValues[1] == -0.5)
        assert(parameterIds[2] == 10 and parameterValues[2] == 0.5)
    end)

    it('sums only supported worn stats and preserves signed values', function()
        local totals =
        {
            projection.calculateWornBonuses(
                {
                    {
                        fullEffect = true,
                        level = 10,
                        mainSkill = 0,
                        defense = 20,
                        ids = { 15001, 15001, 15006, 15019, 16007, 1015001 },
                        values = { 10, -3, 4, 5, 100, 100 },
                    },
                }, 10, 3),
        }
        assert(totals[1] == 7 and totals[5] == 4 and totals[11] == 25)
        assert(totals[2] == 0 and totals[9] == 0)
    end)

    it('excludes gear whose full effectiveness is unsupported', function()
        for _, item in ipairs(
            {
                { fullEffect = false, level = 1,  mainSkill = 0 },
                { fullEffect = true,  level = -1, mainSkill = 0 },
                { fullEffect = true,  level = 1,  mainSkill = 22 },
            }) do
            item.defense = 50
            item.ids = { 15001, -1, -1, -1, -1, -1 }
            item.values = { 100, 0, 0, 0, 0, 0 }
            local totals = { projection.calculateWornBonuses({ item }, 10, 3) }
            for _, total in ipairs(totals) do assert(total == 0) end
        end
    end)

    it('keeps degraded Defense but no bonuses for gear above the class level', function()
        local totals =
        {
            projection.calculateWornBonuses(
                {
                    {
                        fullEffect = true,
                        level = 11,
                        mainSkill = 0,
                        defense = 45,
                        ids = { 15001, -1, -1, -1, -1, -1 },
                        values = { 100, 0, 0, 0, 0, 0 },
                    },
                }, 10, 3),
        }
        assert(totals[11] == 45 and totals[1] == 0)
    end)

    it('counts an admitted shield for every class', function()
        for _, mainSkill in ipairs({ 3, 22, 23 }) do
            local totals =
            {
                projection.calculateWornBonuses(
                    {
                        {
                            fullEffect = true,
                            level = 10,
                            mainSkill = 10,
                            defense = 30,
                            ids = { 15007, 15008, -1, -1, -1, -1 },
                            values = { 2, 2, 0, 0, 0, 0 },
                        },
                    }, 10, mainSkill),
            }
            assert(totals[11] == 30 and totals[6] == 2 and totals[7] == 2,
                'a shield should project Defense, INT and MND for class ' .. mainSkill)
        end
    end)

    it('sums resistance, crafting and gathering ids', function()
        local ids = {}
        local values = {}
        for index = 0, 5 do
            ids[#ids + 1] = 15010 + index
            values[#values + 1] = 1 + index
        end

        for index = 0, 5 do
            ids[#ids + 1] = 15030 + index
            values[#values + 1] = 11 + index
        end

        local totals =
        {
            projection.calculateWornBonuses(
                {
                    {
                        fullEffect = true,
                        level = 10,
                        mainSkill = 0,
                        defense = 0,
                        ids = ids,
                        values = values,
                    },
                }, 10, 3),
        }
        assert(#totals == 38)
        for index = 1, 6 do
            assert(totals[17 + index] == index, 'resistance ' .. index)
            assert(totals[23 + index] == 10 + index, 'crafting or gathering ' .. index)
        end
    end)

    it('returns zero when a combined parameter id is absent', function()
        assert(projection.getParameterValue({ 10, 20 }, { 1, 2 }, 30) == 0)
    end)

    it('sums reviewed battle ids beyond the display set', function()
        local totals =
        {
            projection.calculateWornBonuses(
                {
                    {
                        fullEffect = true,
                        level = 10,
                        mainSkill = 0,
                        defense = 0,
                        ids = { 15018, 15028, 15029, 15020, 15024, 15025 },
                        values = { 5, 6, 7, 8, 9, 10 },
                    },
                }, 10, 3),
        }
        assert(totals[12] == 5 and totals[13] == 6 and totals[14] == 7,
            'attack, magic accuracy, and magic evasion should total')
        assert(totals[15] == 8 and totals[16] == 9 and totals[17] == 10,
            'crit rating and both magic potencies should total')
    end)

    local function gear(overrides)
        local item =
        {
            fullEffect = true,
            level = 10,
            mainSkill = 0,
            defense = 0,
            ids = {},
            values = {},
        }
        for key, value in pairs(overrides or {}) do
            item[key] = value
        end

        return item
    end

    local function conditional(conditionId, conditionValue, parameterId, parameterValue, overrides)
        local item = gear(overrides)
        item.conditionId = conditionId
        item.conditionValue = conditionValue
        item.conditionalParameterId = parameterId or -1
        item.conditionalParameterValue = parameterValue or 0
        return item
    end

    local function totalsFor(items, sanctionActive)
        return { projection.calculateWornBonuses(items, 10, 3, sanctionActive) }
    end

    local function assertAllZero(totals)
        for index, total in ipairs(totals) do
            assert(total == 0, 'slot ' .. index)
        end
    end

    local function stormSet(companions, last)
        local items = { conditional(16007, 5, 15018, 30) }
        for _ = 1, companions do
            items[#items + 1] = conditional(16007, 0)
        end

        items[#items + 1] = last
        return items
    end

    it('fills the critical, support magic, defensive and Store TP slots', function()
        local totals = totalsFor(
            {
                gear(
                    {
                        ids = { 15021, 15022, 15023, 15026, 15027, 15038, 15040, 15041, 15041, 15051 },
                        values = { 1, 2, 3, 4, 5, 6, 7, 2, 10, 9 },
                    }),
            })
        local expected = { 1, 2, 3, 4, 5, 6, 7, 12, 9 }
        for index = 1, 29 do
            assert(totals[index] == 0, 'slot ' .. index)
        end

        for index = 1, 9 do
            assert(totals[29 + index] == expected[index], 'slot ' .. (29 + index))
        end
    end)

    it('grants a set bonus only when enough company pieces are worn', function()
        assert(totalsFor(stormSet(3, conditional(16007, 0)))[12] == 30)
        assert(totalsFor(stormSet(3))[12] == 0)
    end)

    it('does not mix companies in one set count', function()
        assert(totalsFor(stormSet(3, conditional(16008, 0)))[12] == 0)
    end)

    it('neither counts nor pays a piece whose own bonuses do not apply', function()
        for _, overrides in ipairs({ { level = 11 }, { fullEffect = false }, { mainSkill = 22 } }) do
            assert(totalsFor(stormSet(3, conditional(16007, 0, nil, nil, overrides)))[12] == 0)

            local items = stormSet(4)
            items[#items + 1] = conditional(16007, 2, 15018, 7, overrides)
            assert(totalsFor(items)[12] == 30)
        end
    end)

    it('pays every met piece and never a threshold of zero', function()
        assert(totalsFor({ conditional(16009, 2, 15018, 30), conditional(16009, 2, 15018, 30) })[12] == 60)
        assertAllZero(totalsFor({ conditional(16009, 0, 15018, 30), conditional(16009, 0) }))
    end)

    it('pays Sanction gear only while Sanction is active', function()
        local items = { conditional(16010, 1, 15041, 20) }
        assert(totalsFor(items, true)[37] == 20)
        assert(totalsFor(items, false)[37] == 0)
        assert(totalsFor(items)[37] == 0)
        assert(totalsFor(stormSet(4), true)[12] == 30)
        assert(totalsFor(stormSet(3), true)[12] == 0)
    end)

    it('ignores conditional stats without a slot and unknown conditions', function()
        assertAllZero(totalsFor(
            {
                conditional(16010, 1, 15052, -15),
                conditional(16010, 1, 15036, 35),
                conditional(16004, 1, 15018, 30),
            }, true))
    end)
end)
