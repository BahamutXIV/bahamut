-----------------------------------
-- Spec: Taunt
-----------------------------------

dofile('scripts/enum/trait.lua')
dofile('scripts/globals/class_utils/traits.lua')

describe('taunt ability', function()
    local ability = dofile('scripts/actions/abilities/taunt.lua')

    it('attempts Taunted after resolving the action', function()
        local caster, target, params, container = {}, {}, {}, {}
        local resolved, attempted = false, false
        local action =
        {
            doAction = function(source, recipient, values, results)
                assert(source == caster and recipient == target)
                assert(values == params and results == container)
                resolved = true
            end,
            tryStatus = function(source, recipient, values, results, enabled)
                assert(resolved)
                assert(source == caster and recipient == target)
                assert(values == params and results == container and enabled)
                attempted = true
            end,
        }
        ability.onUseAbility(caster, target, params, action, container)
        assert(attempted)
    end)

    it('keeps Swift Taunt reducing the recast by 15000 ms', function()
        local params = { recastTimeMs = 60000 }
        local caster =
        {
            hasTrait = function(traitId)
                assert(traitId == bahamut.trait.SWIFT_TAUNT)
                return true
            end,
        }
        ability.onAbilityStart(caster, {}, params)
        assert(params.recastTimeMs == 45000)
    end)
end)
