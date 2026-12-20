-----------------------------------
-- Spec: Item catalog binding vocabulary
-----------------------------------

describe('getItemGamedata -> getItemData rename', function()
    it('registers getItemData as a callable global and drops getItemGamedata', function()
        local fixtureRoot = 'src/test/tests/fixtures/lua/map_runtime_item_data'
        local app = bahamut.test.newApplication()
        app:useScriptsRoot(fixtureRoot)

        local player = app:newPlayer({ sessionId = 0x100 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'binding vocabulary fixture login should succeed (error=' .. loginResult.errorName .. ')')

        local bindingType = app:luaGlobalString('ITEM_DATA_GET_ITEM_DATA_TYPE')
        assert(bindingType == 'function',
            'getItemData must be registered as a real global function, got ' .. tostring(bindingType))

        local oldNameGone = app:luaGlobalNumber('ITEM_DATA_OLD_NAME_GONE')
        assert(oldNameGone == 1,
            'getItemGamedata must no longer exist as a global once renamed to getItemData')

        local itemId = app:luaGlobalNumber('ITEM_DATA_GIL_ITEM_ID')
        assert(itemId == 1000001,
            'getItemData must expose the stable retail identity as itemId')

        local catalogIdGone = app:luaGlobalNumber('ITEM_DATA_CATALOG_ID_GONE')
        assert(catalogIdGone == 1,
            'getItemData must not expose the removed catalogID alias')

        -- The fixture's onLogin hook already calls getItemData(1000001) (a
        -- known item id) and getItemData(9999999) (an unknown one), proving
        -- the global executes end to end through the real LuaHost
        -- without erroring and returns a lookup result shape (nil for the
        -- unknown id) rather than raising.
        local missingWasNil = app:luaGlobalNumber('ITEM_DATA_MISSING_WAS_NIL')
        assert(missingWasNil == 1,
            'getItemData should return nil, not error, for an id absent from the catalog')
    end)
end)

describe('changeChocoboAppearance -> setChocoboAppearance rename', function()
    it('registers setChocoboAppearance as a player method and drops changeChocoboAppearance', function()
        local fixtureRoot = 'src/test/tests/fixtures/lua/map_runtime_binding_vocabulary'
        local app = bahamut.test.newApplication()
        app:useScriptsRoot(fixtureRoot)

        local player = app:newPlayer({ sessionId = 0x100 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'binding vocabulary fixture login should succeed (error=' .. loginResult.errorName .. ')')

        local methodType = app:luaGlobalString('CHOCOBO_VOCAB_SET_CHOCOBO_APPEARANCE_TYPE')
        assert(methodType == 'function',
            'setChocoboAppearance must be registered as a player method, got ' .. tostring(methodType))

        local oldNameGone = app:luaGlobalNumber('CHOCOBO_VOCAB_CHANGE_CHOCOBO_APPEARANCE_GONE')
        assert(oldNameGone == 1,
            'changeChocoboAppearance must no longer exist on the player handle once renamed to setChocoboAppearance')
    end)
end)
