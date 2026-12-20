-----------------------------------
-- Test Framework Smoke Check
-----------------------------------

describe('bahamut_test framework smoke', function()
    describe('nested suite', function()
        local counter

        setup(function()
            counter = 0
        end)

        before_each(function()
            counter = counter + 1
        end)

        it('observes setup once', function()
            assert(counter == 1, 'before_each ran once after setup')
        end)

        it('observes before_each each test', function()
            assert(counter == 2, 'before_each ran a second time')
        end)
    end)
end)
