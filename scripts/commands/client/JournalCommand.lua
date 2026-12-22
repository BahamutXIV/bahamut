-----------------------------------
-- Command: Journal
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

-- worldMaster row: remaining allowance after a paid accept or retry.
local MSG_LEVE_ALLOWANCE_REMAINING = 50141

local function normalizeJournalId(journalId)
    if type(journalId) ~= 'number' or journalId % 1 ~= 0 then
        return nil
    end

    local id = journalId < 0 and journalId + 0x100000000 or journalId
    if id >= bahamut.actorId.QUEST_MASK and id <= 0xA0FFFFFF then
        id = id - bahamut.actorId.QUEST_MASK
    end

    return id
end

local function sendRetryOutcome(player, outcome)
    if outcome ~= nil and outcome.refusal == 'noAllowance' then
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.M50_HAVE_RUN_OUT_LEVE_ALLOWANCES,
            bahamut.messageType.SYSTEM)
    elseif outcome ~= nil and outcome.refusal == nil then
        player:sendGameMessage(getWorldMaster(), MSG_LEVE_ALLOWANCE_REMAINING, bahamut.messageType.SYSTEM,
            outcome.allowance)
    else
        player:sendMessage(bahamut.messageType.SYSTEM, '', 'The guildleve could not be retried.')
    end
end

function commandObject.onEventStarted(player, command, triggerName, journalId, subIndex)
    -- Break is subindex 1 for a quest, 2 for a regional leve and 3 for a local leve.
    -- Retry is subindex 4 for a regional leve and 5 for a local leve.
    if subIndex == 4 then
        local id = normalizeJournalId(journalId)
        sendRetryOutcome(player,
            id and id >= 1 and id <= 0xFFFF and player:retryRegionalGuildleve(id) or nil)
        player:endEvent()
        return
    end

    if subIndex == 5 then
        local id = normalizeJournalId(journalId)
        local definition = id and bahamut.guildleve and bahamut.guildleve.getById(id)
        sendRetryOutcome(player,
            definition and definition.category == 'local' and player:retryLocalGuildleve(id) or nil)
        player:endEvent()
        return
    end

    if subIndex == 2 then
        local id = normalizeJournalId(journalId)
        if id and id >= 1 and id <= 0xFFFF and player:breakRegionalGuildleve(id) ~= true then
            player:sendMessage(bahamut.messageType.SYSTEM, '', 'The guildleve could not be abandoned.')
        end

        player:endEvent()
        return
    end

    if subIndex == 3 then
        local id = normalizeJournalId(journalId)
        local definition = id and bahamut.guildleve and bahamut.guildleve.getById(id)
        if definition and definition.category == 'local' then
            local snapshot = player:getLocalGuildleveCraftResults(id)
            if snapshot and not snapshot.reservationPending then
                player:abandonLocalGuildleve(id, snapshot.variant,
                    snapshot.generation, snapshot.commissionId)
            end

            player:endEvent()
            return
        end
    end

    player:abandonQuest(journalId)
    player:endEvent()
end

return commandObject
