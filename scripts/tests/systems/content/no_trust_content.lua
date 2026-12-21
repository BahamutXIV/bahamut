-----------------------------------
-- Spec: battle tutorial openings declare no trusts
-----------------------------------

dofile('scripts/globals/interaction/content.lua')
dofile('scripts/globals/no_trust_content.lua')

describe('no-trust content', function()
    it('declares the three battle tutorial opening areas', function()
        for _, areaName in ipairs({ 'SimpleContent30010', 'SimpleContent30002', 'SimpleContent30079' }) do
            local declared = bahamut.content.declared[areaName]
            assert(declared ~= nil and declared.noTrusts == true, areaName .. ' should declare noTrusts')
            assert(declared.script == nil, areaName .. ' keeps its normal script route')
        end
    end)

    it('declares nothing beyond the three openings', function()
        local count = 0
        for _, declared in pairs(bahamut.content.declared) do
            if declared.noTrusts then count = count + 1 end
        end

        assert(count == 3, 'only the three openings forbid trusts')
    end)
end)
