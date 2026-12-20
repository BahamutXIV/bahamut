-----------------------------------
-- Spec: Populace NM Rush Guide
-----------------------------------

describe('Populace NM Rush Guide', function()
    local function load()
        local trace = { talks = {} }
        local env =
        {
            bahamut =
            {
                skirmish =
                {
                    talk = function(player, npc)
                        trace.talks[#trace.talks + 1] = { player = player, npc = npc }
                    end,
                },
            },
        }
        env._G = env
        for _, name in ipairs({ 'type', 'tostring', 'pairs', 'ipairs', 'assert' }) do
            env[name] = _G[name]
        end

        local chunk, err = loadfile('scripts/actor_templates/populace/PopulaceNMRushGuide.lua')
        assert(chunk, 'failed to load PopulaceNMRushGuide.lua: ' .. tostring(err))
        setfenv(chunk, env)
        return chunk(), trace
    end

    it('hands the talk to the Skirmish entry and exit', function()
        local entity, trace = load()
        local player, npc = {}, { actorClassId = 1002087 }
        entity.onEventStarted(player, npc, 'talkDefault')
        assert(#trace.talks == 1 and trace.talks[1].player == player and trace.talks[1].npc == npc,
            'the guide and the isle exit guides share bahamut.skirmish.talk')
    end)

    it('initializes as a plain event populace', function()
        local entity = load()
        local a, b, c, d = entity.init({})
        assert(a == false and b == false and c == 0 and d == 0)
    end)
end)
