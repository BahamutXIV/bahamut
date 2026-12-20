-----------------------------------
-- Command: NPC Linkshell Chat
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, command, triggerName, npcLsId)
    -- Prefer the zero-based index hint. Otherwise use the sole pending linkshell.
    local hint = npcLsId or -1
    local questId = player:getNpcLsQuestForIndex(hint)
    if questId == 0 then
        questId = player:getSolePendingNpcLsQuest()
    end

    -- NPC linkshell reads advance inline because the client sends no update.
    if questId ~= 0 then
        local quest = player:getQuest(questId)
        local questDef = Quest.getByQuestId(questId)
        if quest ~= nil and questDef ~= nil and questDef.onNpcLS ~= nil then
            questDef.onNpcLS(player, quest, quest:getNpcLsFrom(), quest:getNpcLsMsgStep())
            return
        end
    end

    -- Close unclaimed clicks so the client does not remain locked in this window.
    player:endEvent()
end

return commandObject
