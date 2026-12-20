-----------------------------------
-- Spec: Crafting Facility Production Callers
-----------------------------------

dofile('scripts/enum/item.lua')
dofile('scripts/enum/enpc_class.lua')

describe('Crafting facility production callers', function()
    local function loadScript(path, env)
        env._G = env
        for _, name in ipairs(
            {
                'ipairs', 'pairs', 'type', 'tonumber', 'tostring', 'string',
                'table', 'math', 'assert', 'setmetatable', 'getmetatable', 'unpack',
            }) do
            env[name] = _G[name]
        end

        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
        setfenv(chunk, env)
        return chunk()
    end

    it('routes camp support to tier one of the shared facility flow', function()
        local purchase
        local finished = false
        local ended = false
        local env =
        {
            bahamut =
            {
                item = bahamut.item,
                enpcClass = bahamut.enpcClass,
                crafting =
                {
                    purchase = function(...)
                        purchase = { ... }
                        return false
                    end,
                },
            },
            callClientFunction = function(_player, name)
                if name == 'talkWelcome' then return 1 end

                if name == 'finishTalkTurn' then finished = true end
            end,
        }
        local player = { endEvent = function() ended = true end }
        local npc = {}

        loadScript('scripts/actor_templates/populace/PopulaceCampSubMaster.lua', env)
            .onEventStarted(player, npc, 'talkDefault')

        assert(purchase ~= nil and purchase[1] == player and purchase[2] == npc and
            purchase[3] == 1,
            'camp support should use the shared tier-one purchase flow')
        assert(finished and ended, 'camp support should retain generic event cleanup')
    end)

    it('routes shop facility choices to their selected tier', function()
        local purchase
        local facilityArguments
        local modeCalls = 0
        local finished = false
        local ended = false
        local env =
        {
            bahamut =
            {
                item = bahamut.item,
                enpcClass = bahamut.enpcClass,
                crafting =
                {
                    purchase = function(...)
                        purchase = { ... }
                        return false
                    end,
                },
            },
            callClientFunction = function(_player, name, ...)
                if name == 'welcomeTalk' then return true end

                if name == 'selectMode' then
                    modeCalls = modeCalls + 1
                    return modeCalls == 1 and 3 or -3
                end

                if name == 'selectFacility' then
                    facilityArguments = { ... }
                    return 2
                end

                if name == 'finishTalkTurn' then finished = true end
            end,
        }
        local player = { endEvent = function() ended = true end }
        local npc = { getActorClassId = function() return 1000159 end }

        loadScript('scripts/actor_templates/populace/shop/PopulaceShopSalesman.lua', env)
            .onEventStarted(player, npc, 'talkDefault')

        assert(facilityArguments ~= nil and facilityArguments[2] == 35 and
            facilityArguments[3] == 3,
            'the existing client selector should retain the NPC supported class and three tier choices')
        assert(purchase ~= nil and purchase[1] == player and purchase[2] == npc and
            purchase[3] == 2,
            'the shared facility flow should receive the selected shop tier')
        assert(finished and ended, 'shop facility selection should retain generic cleanup')
    end)
end)
