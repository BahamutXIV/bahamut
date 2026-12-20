-----------------------------------
-- Command: Request Quest Journal
-----------------------------------

-- The client shows its own "Map failed to unfurl" dialog inside this window.
local journalRequestBlockSeconds = 10

---@type BahamutClientCommand
local commandObject = {}

local function collectJournal(player, quest, getter)
    local ok, values = pcall(function()
        return { getter(player, quest) }
    end)
    if ok then
        return values
    end

    bahamut.log.error('RequestQuestJournalCommand: quest ' .. tostring(quest:getQuestId())
        .. ' failed: ' .. tostring(values))
    player:blockInformationRequests(journalRequestBlockSeconds)
    return {}
end

-- A held local leve answers its detail request from the leve journal. A1 is the variant
-- (the extra argument of the detail texts), A3 the produced count, A4 the attempts left,
-- a positive A5 shows the progress rows and A7 is the Retry allowance read as offerLimit.
-- xivl-client-scripts:docs/guildleve-journal-lifecycle.md#type-2-detail-payload
local function sendLocalLeveDetail(player, questId, mapCode)
    if mapCode ~= nil or type(questId) ~= 'number' or questId % 1 ~= 0 or questId < 0 then
        return false
    end

    local definition = bahamut.guildleve and bahamut.guildleve.getById(questId)
    if not definition or definition.category ~= 'local' then
        return false
    end

    local detail = player:getLocalGuildleveJournalDetail(questId)
    if not detail then
        return false
    end

    local produced, remaining, showProgress = 0, 0, 0
    local results = player:getLocalGuildleveCraftResults(questId)
    if results then
        produced = tonumber(results.producedQuantity) or 0
        remaining = results.attemptsRemaining
        showProgress = 1
    end

    player:sendUserData('requestedData', 'qtdata', questId, detail.variant, 0, produced,
        remaining, showProgress, 0, detail.retryAllowance)
    return true
end

function commandObject.onEventStarted(player, actor, trigger, questId, mapCode)
    if sendLocalLeveDetail(player, questId, mapCode) then
        player:endEvent()
        return
    end

    local quest = player:getQuest(questId)
    if quest == nil then
        player:endEvent()
        return
    end

    local questDef = Quest.getByQuestId(questId)

    local info = {}
    if mapCode == nil then
        if questDef ~= nil and questDef.getJournalInformation ~= nil then
            info = collectJournal(player, quest, questDef.getJournalInformation)
        end

        if #info == 0 then
            player:sendUserData('requestedData', 'qtdata', quest:getQuestId(),
                quest:getPhase(), nil)
        else
            player:sendUserData('requestedData', 'qtdata', quest:getQuestId(),
                quest:getPhase(), unpack(info))
        end
    else
        if questDef ~= nil and questDef.getJournalMarkers ~= nil then
            info = collectJournal(player, quest, questDef.getJournalMarkers)
        end

        if #info == 0 then
            player:sendUserData('requestedData', 'qtmap', quest:getQuestId(), nil)
        else
            player:sendUserData('requestedData', 'qtmap', quest:getQuestId(),
                unpack(info))
        end
    end

    player:endEvent()
end

return commandObject
