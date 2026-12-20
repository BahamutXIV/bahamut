-----------------------------------
-- Item lookup for GM commands
-----------------------------------

bahamut            = bahamut or {}
bahamut.itemLookup = bahamut.itemLookup or {}

-- Resolves a numeric ID or a catalog name through getItemData, which keys names
-- by the GM name rule (case, spaces, underscores, apostrophes). A result outside
-- categoryPrefix is refused; an ambiguous name returns only the candidate IDs inside it.
function bahamut.itemLookup.resolveInCategory(itemArg, categoryPrefix)
    if itemArg == nil then return nil end

    local id = tonumber(itemArg)
    if id ~= nil and (id < 1 or id % 1 ~= 0 or id > 4294967295) then
        return nil
    end

    local prefixLength     = #categoryPrefix
    local item, candidates = getItemData(id or itemArg)
    if item == nil then
        if id == nil and candidates ~= nil then
            local eligible = {}
            for _, candidateId in ipairs(candidates) do
                local candidate = getItemData(candidateId)
                if candidate ~= nil and string.sub(candidate.category, 1, prefixLength) == categoryPrefix then
                    eligible[#eligible + 1] = candidateId
                end
            end

            if #eligible > 0 then return nil, eligible end
        end

        return nil
    end

    if string.sub(item.category, 1, prefixLength) ~= categoryPrefix then
        return nil
    end

    return item
end
