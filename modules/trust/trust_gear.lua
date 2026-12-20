-----------------------------------
-- Trust gear
-- Chooses the trust loadout: the class and job it fights as and the gear
-- it wears at a level. Pure functions over the generated gear rows, so the
-- module test runs them in a bare Lua state.
--
-- A gear row is { personaId, classOrJobId, minLevel, equipSlot, itemId }.
-- Persona 0 is every persona and class 0 is every class. For each equip slot
-- the winning row has the highest minLevel * 8 + (persona row ? 4 : 0) +
-- class rank among the rows at or below the level, where the rank is 0 for any
-- class, 1 for the trust's class and 2 for its job.
-----------------------------------

local ARROW_ITEM_ID = 3920004

-- Receives the rules table and the gear rows.
return function(rules, rows)
    local gear = {}

    function gear.selectBySlot(personaId, classId, jobId, level)
        local best = {}
        for _, row in ipairs(rows) do
            local rowPersona, rowClass, minLevel, slot, itemId = row[1], row[2], row[3], row[4], row[5]
            if minLevel <= level and (rowPersona == 0 or rowPersona == personaId) then
                local classRank
                if rowClass == 0 then
                    classRank = 0
                elseif rowClass == classId then
                    classRank = 1
                elseif jobId ~= 0 and rowClass == jobId then
                    classRank = 2
                end

                if classRank then
                    local rank = minLevel * 8 + (rowPersona ~= 0 and 4 or 0) + classRank
                    local current = best[slot]
                    if not current or rank > current.rank then
                        best[slot] = { rank = rank, itemId = itemId }
                    end
                end
            end
        end

        local bySlot = {}
        for slot, entry in pairs(best) do
            bySlot[slot] = entry.itemId
        end

        return bySlot
    end

    -- Item ids in equip slot order. An archer also carries arrows.
    function gear.select(personaId, classId, jobId, level)
        local bySlot = gear.selectBySlot(personaId, classId, jobId, level)
        local slots = {}
        for slot in pairs(bySlot) do
            slots[#slots + 1] = slot
        end

        table.sort(slots)

        local items = {}
        for _, slot in ipairs(slots) do
            items[#items + 1] = bySlot[slot]
        end

        if classId == 7 then
            items[#items + 1] = ARROW_ITEM_ID
        end

        return items
    end

    -- The level is clamped to 1..50. Returns nil for an id a persona cannot take up.
    function gear.loadout(personaId, classOrJobId, characterLevel)
        local level = rules.trustLevel(characterLevel)
        local classId, jobId = rules.resolveClass(classOrJobId, level)
        if not classId then
            return nil
        end

        return
        {
            classId = classId,
            jobId = jobId,
            level = level,
            gear = gear.select(personaId, classId, jobId, level),
        }
    end

    return gear
end
