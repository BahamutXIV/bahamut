-----------------------------------
-- Spec: Live Settings
-----------------------------------

describe('live settings publish (bahamut.settings)', function()
    it('publishes the shared server identity and editable login message', function()
        assert(bahamut.settings.main.SERVER_NAME == 'Bahamut',
            'server identity should use the tracked default')
        assert(bahamut.settings.main.SERVER_MESSAGE == 'Welcome to {SERVER_NAME}!',
            'the login message should retain the server-name token for runtime substitution')
    end)

    it('world HTTP defaults stay local and opt-in', function()
        assert(type(bahamut.settings.network.SQL_PORT) == 'number', 'SQL_PORT should publish as a number')
        assert(bahamut.settings.network.ENABLE_HTTP == false,
            'world HTTP should be disabled by default')
        assert(bahamut.settings.network.HTTP_HOST == '127.0.0.1',
            'world HTTP should bind loopback by default')
        assert(bahamut.settings.network.HTTP_PORT == 54996,
            'world HTTP should use the next free Bahamut service port')
    end)
end)
