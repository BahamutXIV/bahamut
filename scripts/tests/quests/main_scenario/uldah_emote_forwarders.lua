-----------------------------------
-- Spec: Uldah emote forwarders
-----------------------------------

-- The teach and calm-the-miners beats reach the quest layer only through
-- these zone forwarders; a trigger filter that mangles the emoteDefault
-- prefix silently eats the beat before dispatch ever runs.
describe('Uldah miner emote forwarders', function()
    local files =
    {
        'scripts/zones/Uldah/npcs/Man0u1_Manic_Miner_MasterPast_5.lua',
        'scripts/zones/Uldah/npcs/Man0u1_Maddened_Miner_MasterPast_5.lua',
        'scripts/zones/Uldah/npcs/Man0u1_Flhaminn_Teach.lua',
    }

    local function driveTrigger(path, triggerName)
        local chunk, err = loadfile(path)
        assert(chunk ~= nil, 'forwarder must load: ' .. tostring(err))
        local entity = chunk()
        local routed = {}
        local saved = bahamut.questDispatch
        bahamut.questDispatch =
        {
            tryRouteEvent = function(_player, _npc, routeName)
                routed[#routed + 1] = routeName
                return true
            end,
        }
        local ok, callErr = pcall(entity.onEventStarted,
            { endEvent = function() end },
            { actorName = 'stub_actor' },
            triggerName)
        bahamut.questDispatch = saved
        assert(ok, 'forwarder must not error: ' .. tostring(callErr))
        return routed
    end

    for _, path in ipairs(files) do
        it(path .. ' routes talks and every emote step', function()
            for _, trigger in ipairs(
                {
                    'talkDefault',
                    'emoteDefault1', 'emoteDefault2', 'emoteDefault3',
                    'emoteDefault4', 'emoteDefault5', 'emoteDefault6',
                }) do
                local routed = driveTrigger(path, trigger)
                assert(#routed == 1 and routed[1] == 'stub_actor',
                    path .. ' must route ' .. trigger .. ', routed ' .. tostring(#routed))
            end

            local ignored = driveTrigger(path, 'noticeEvent')
            assert(#ignored == 0, path .. ' must swallow noticeEvent before dispatch')
        end)
    end
end)
