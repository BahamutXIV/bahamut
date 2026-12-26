-----------------------------------
-- Command: Request Information
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, command, triggerName, dataName, journalIndex)
    if dataName == 'glHist' then
        -- The client drops the first value and reads eight leve ids, 0 for an empty button.
        -- xivl-client-scripts:docs/guildleve-history-window-contract.md, Reply route
        local ids = player:getGuildleveHistoryIds()
        player:sendUserData('requestedData', 'glHist', 0, ids[1] or 0, ids[2] or 0, ids[3] or 0, ids[4] or 0,
            ids[5] or 0, ids[6] or 0, ids[7] or 0, ids[8] or 0)
        player:endEvent()
        return
    end

    local detail
    local validIndex = type(journalIndex) == 'number' and
        journalIndex >= 1 and journalIndex <= 8 and journalIndex % 1 == 0
    if dataName == 'activegl' and validIndex then
        detail = player:getRegionalGuildleveJournalDetail(journalIndex - 1)
    end

    -- A1 is the Retry allowance of a Failed entry, zero otherwise. A2 is zero, with the
    -- evaluation and stage icon hidden. Payload positions:
    -- xivl-client-scripts:docs/guildleve-journal-lifecycle.md, Type-1 detail payload.
    player:sendUserData('requestedData', 'activegl', validIndex and journalIndex or 0,
        detail and detail.retryAllowance or 0, 0, detail and detail.rewardItem1 or 0, detail and detail.rewardQuantity1 or 0,
        detail and detail.rewardItem2 or 0, detail and detail.rewardQuantity2 or 0, 0, false)
    player:endEvent()
end

return commandObject
