-----------------------------------
-- Command: Party Target
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

-- [mapped id] = message icon. Ids 1-8 are self signs, 100-107 target marks.
-- xivl-client-scripts:docs/linkshell-party-command-contracts.md
local selfSigns =
{
    [0] = 0,   -- Clear
    [1] = 304, -- Watch my HP!
    [2] = 305, -- Watch my MP!
    [3] = 306, -- Watch my TP!
    [5] = 308, -- I need enhancing magic!
    [6] = 309, -- I am enfeebled!
    [7] = 310, -- Good!
    [8] = 311, -- Bad!
}

local targetMarks =
{
    [0]   = 0,   -- Clear
    [100] = 296, -- Attack this target!
    [101] = 297, -- Focus on this target!
    [102] = 298, -- Stop this target!
    [104] = 299, -- Do not attack this target!
    [105] = 300, -- General mark Spade
    [106] = 301, -- General mark Club
    [107] = 302, -- General mark Diamond
}


function commandObject.onEventStarted(player, actor, triggerName, commandValue, category, unk1, unk2, targetActor, unk3, unk4, unk5, unk6)
    local categoryKind = tonumber(category)
    local icons = (categoryKind == 1 and selfSigns) or (categoryKind == 2 and targetMarks) or nil
    local iconIndex = icons and icons[commandValue]
    local targetId = categoryKind == 2 and bahamut.eventActor.idOrZero(targetActor) or nil

    -- An unmapped id, a missing category or a mark without a target writes nothing.
    if iconIndex == nil or targetId == 0 then
        player:endEvent()
        return
    end

    player:setPartySign(commandValue, targetId)

    local worldMaster = getWorldMaster()
    local textId = bahamut.gameMessage.MARK_REMOVED
    if iconIndex ~= 0 then
        textId = categoryKind == 1 and bahamut.gameMessage.ALLY_SIGN_SET or bahamut.gameMessage.TARGET_MARKED
    end

    player:sendGameMessage(player, worldMaster, textId, bahamut.messageType.SYSTEM, player, iconIndex)
    player:endEvent()
end

return commandObject
