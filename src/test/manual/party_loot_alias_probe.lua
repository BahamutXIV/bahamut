-- Test-only overlay on one existing NPC; dispatch through native EventStart.
local entity = {}
function entity.onEventStarted(player, npc)
    -- The observer reads _G; cached NPC environments keep bare writes private.
    _G.PARTY_LOOT_CALLBACK_COUNT = (_G.PARTY_LOOT_CALLBACK_COUNT or 0) + 1
    _G.PARTY_LOOT_MARKER_READ    = player:getCharVar(PARTY_LOOT_ACCEPTANCE_MARKER)
    player:endEvent()
    local suffix = PARTY_LOOT_ACCEPTANCE_MARKER:sub(4)
    local mode   = PARTY_LOOT_ACCEPTANCE_MODE
    if mode == 'canonical' then
        player:setCharVar(PARTY_LOOT_ACCEPTANCE_MARKER, 0)
    elseif mode == 'mixed' then
        player:setCharVar('oL:' .. suffix, 0)
    elseif mode == 'unicode' then
        player:setCharVar(string.char(195, 178) .. 'l:' .. suffix, 0)
    elseif mode == 'clear_o' then
        player:clearVarsWithPrefix('o')
    elseif mode == 'clear_percent' then
        player:clearVarsWithPrefix('%')
    elseif mode == 'clear_underscore' then
        player:clearVarsWithPrefix('_')
    elseif mode == 'clear_empty' then
        player:clearVarsWithPrefix('')
    else
        error('unsupported party loot probe mode')
    end
end
return entity
