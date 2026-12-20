-----------------------------------
-- Spec: Crafting Facility Support
-----------------------------------

describe('Crafting facility support', function()
    setup(function()
        dofile('scripts/enum/actor_class_graphic.lua')
    end)

    local function loadFacilities(rec)
        local env = {}
        env._G = env
        for _, name in ipairs({ 'ipairs', 'tonumber', 'type' }) do
            env[name] = _G[name]
        end

        env.bahamut = { messageType = { SYSTEM = 0 }, classId = bahamut.classId, actorClassGraphic = bahamut.actorClassGraphic }
        env.callClientFunction = function(player, functionName, _target, price)
            rec.confirmed = { player = player, functionName = functionName, price = price }
            return rec.confirmation
        end

        local chunk, err = loadfile('scripts/globals/crafting.lua')
        assert(chunk, 'failed to load crafting.lua: ' .. tostring(err))
        setfenv(chunk, env)
        chunk()
        return env.bahamut.crafting, env
    end

    it('maps known providers to their supported class', function()
        local facilities = loadFacilities({})
        assert(facilities.providerClass(1600017) == 29,
            'the carpenter provider should support class 29')
        assert(facilities.providerClass(1000613) == 0,
            'a generic provider should be distinguishable from a missing provider')
        assert(facilities.providerClass(1) == nil,
            'an unknown actor class should not offer a facility')
    end)

    it('prices supported tiers and restricts generic providers', function()
        local facilities = loadFacilities({})
        assert(facilities.price(1600017, 1) == 200,
            'tier one should use its configured price')
        assert(facilities.price(1600017, 2) == 400,
            'tier two should use its configured price')
        assert(facilities.price(1600017, 3) == 1000,
            'tier three should use its configured price')
        assert(facilities.price(1000613, 2) == -1,
            'a generic provider should not sell higher tiers')
    end)

    it('requires the native purchase operation and client confirmation', function()
        local rec = { confirmation = true }
        local facilities, env = loadFacilities(rec)
        local player = {}
        local npc = { getActorClassId = function() return 1600017 end }

        assert(facilities.purchase(player, npc, 1) == false,
            'purchase should be unavailable without its native transaction')
        assert(rec.confirmed == nil,
            'the player should not be prompted before the native purchase exists')

        player.purchaseCraftingFacility = function(_self, actorClassId, tier)
            rec.purchase = { actorClassId = actorClassId, tier = tier }
            return true
        end
        rec.confirmation = false
        assert(facilities.purchase(player, npc, 1) == false,
            'an unconfirmed purchase should not reach the native transaction')
        assert(rec.purchase == nil, 'an unconfirmed facility must not be purchased')

        rec.confirmation = 1
        assert(facilities.purchase(player, npc, 1) == true,
            'a confirmed purchase should call the native transaction')
        assert(rec.confirmed.functionName == 'confirmUseFacility'
            and rec.confirmed.price == 200,
            'the client should confirm the selected tier price')
        assert(rec.purchase.actorClassId == 1600017 and rec.purchase.tier == 1,
            'the native transaction should receive the provider and tier')
        assert(type(env.bahamut.crafting.purchase) == 'function',
            'the global purchase entry point should remain available to actor scripts')
    end)
end)
