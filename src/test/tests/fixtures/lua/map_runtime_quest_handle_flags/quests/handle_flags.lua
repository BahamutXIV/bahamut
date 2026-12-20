-- Real-handle probe for the named-flag methods: the runtime hands a quest hook
-- a userdata handle, so this loads the production framework from the repository
-- root rather than standing in for it. ctest runs from the repo root.
package.path = 'scripts/?.lua;' .. package.path

local kInteractionGlobals =
{
    'scripts/globals/events.lua',
    'scripts/globals/interaction/actor_base.lua',
    'scripts/globals/interaction/quest.lua',
    'scripts/globals/interaction/quest_dispatch.lua',
    'scripts/globals/interaction/quest_transition.lua',
}

for _, path in ipairs(kInteractionGlobals) do
    dofile(path)
end

local quest = Quest:new(120009)
quest.flags = { DONE = 3 }

quest.exerciseHandleFlags = function(player, ownedQuest)
    HANDLE_FLAG_INITIAL = ownedQuest:getFlag('DONE') and 1 or 0
    ownedQuest:setFlag('DONE', true)
    HANDLE_FLAG_AFTER_SET = ownedQuest:getFlag('DONE') and 1 or 0

    -- The write is a named CharVar upsert with no separate flush, so a
    -- fresh handle for the same character must read it back immediately.
    local fetched = player:getQuest(120009)
    HANDLE_FLAG_VIA_PLAYER = fetched:getFlag('DONE') and 1 or 0

    local unknownOk = pcall(function()
        return ownedQuest:getFlag('NOT_DECLARED')
    end)
    HANDLE_FLAG_UNKNOWN_NAME = unknownOk and 1 or 0

    -- The player form resolves its own handle, so a write through it has to
    -- reach the same bit the hook's handle already holds.
    quest:setFlag(player, 'DONE', false)
    HANDLE_FLAG_PLAYER_CLEARED = ownedQuest:getFlag('DONE') and 1 or 0
    quest:setFlag(player, 'DONE', true)
    HANDLE_FLAG_PLAYER_FORM = quest:getFlag(player, 'DONE') and 1 or 0
end

quest.exerciseStaleHandleFlags = function(player, ownedQuest)
    player:abandonQuest(120009)
    local ok, err = pcall(function()
        ownedQuest:setFlag('DONE', true)
    end)
    HANDLE_FLAG_STALE_OK = ok and 1 or 0
    HANDLE_FLAG_STALE_MESSAGE = tostring(err)

    local playerOk, playerErr = pcall(function()
        quest:setFlag(player, 'DONE', true)
    end)
    HANDLE_FLAG_NOT_OWNED_OK = playerOk and 1 or 0
    HANDLE_FLAG_NOT_OWNED_MESSAGE = tostring(playerErr)
end

return quest
