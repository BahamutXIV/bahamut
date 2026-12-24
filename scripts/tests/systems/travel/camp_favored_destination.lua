-----------------------------------
-- Spec: Camp Favored Destination Registration
-----------------------------------

dofile('scripts/enum/aetheryte.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')

local BEARDED_ROCK_WARDEN = 1500007
local DRYBONE_WARDEN = 1500074

describe('Camp favored destination registration', function()
    local function loadScript(path, env)
        env._G = env
        for _, name in ipairs({ 'ipairs', 'pairs', 'type' }) do
            env[name] = _G[name]
        end

        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
        setfenv(chunk, env)
        return chunk()
    end

    -- Talks to a gatewarden and returns what the server did.
    local function talk(options)
        local record = { defTalk = nil, stored = {}, charged = {}, messages = {}, ended = 0 }
        local slots = options.slots or {}
        local gil = options.gil or 100000
        local env =
        {
            bahamut =
            {
                aetheryte = {},
                item = bahamut.item,
                inventoryLocation = bahamut.inventoryLocation,
                gameMessage = bahamut.gameMessage,
                messageType = bahamut.messageType,
            },
        }
        for name, value in pairs(bahamut.aetheryte) do
            env.bahamut.aetheryte[name] = value
        end

        env.bahamut.guildleve =
        {
            handleDeliveryEvent = function() return options.delivery == true end,
        }
        env.getWorldMaster = function() return 'worldMaster' end
        env.callClientFunction = function(_player, functionName, _self, ...)
            assert(functionName == 'defTalk')
            record.defTalk = { ... }
            return options.choice
        end

        loadScript('scripts/globals/aetheryte.lua', env)
        local entity = loadScript('scripts/actor_templates/populace/PopulaceCampMaster.lua', env)

        local currency =
        {
            hasItem = function(_self, itemId, quantity)
                return itemId == bahamut.item.GIL and gil >= quantity
            end,
            removeItem = function(_self, itemId, quantity)
                table.insert(record.charged, { itemId, quantity })
            end,
        }
        local player =
        {
            getCharVar = function(_self, name)
                return slots[tonumber(name:match('^favoredAetheryte(%d)$'))] or 0
            end,
            setFavoredAetheryte = function(_self, slot, aetheryteId)
                table.insert(record.stored, { slot, aetheryteId })
            end,
            getItemPackage = function(_self, packageId)
                assert(packageId == bahamut.inventoryLocation.CURRENCY)
                return currency
            end,
            sendGameMessage = function(_self, _sender, _worldMaster, textId)
                table.insert(record.messages, textId)
            end,
            endEvent = function()
                record.ended = record.ended + 1
            end,
        }
        local npc =
        {
            getActorClassId = function() return options.actorClassId or BEARDED_ROCK_WARDEN end,
        }

        entity.onEventStarted(player, npc, 'talkDefault')
        return record
    end

    local function assertRegistered(record, slot, aetheryteId, fee)
        assert(#record.stored == 1 and record.stored[1][1] == slot and record.stored[1][2] == aetheryteId,
            'the camp should be stored in slot ' .. slot)
        assert(#record.charged == 1 and record.charged[1][1] == bahamut.item.GIL and record.charged[1][2] == fee,
            'the registration should cost ' .. fee .. ' gil')
        assert(record.ended == 1)
    end

    local function assertRefused(options)
        local record = talk(options)
        assert(#record.stored == 0 and #record.charged == 0, 'nothing should be stored or charged')
        assert(record.ended == 1)
        return record
    end

    it('hands defTalk the three stored slots', function()
        local record = talk({ slots = { 1280032, 0, 1280092 } })
        assert(record.defTalk[1] == 1280032 and record.defTalk[2] == 0 and record.defTalk[3] == 1280092)

        record = talk({})
        assert(record.defTalk[1] == 0 and record.defTalk[2] == 0 and record.defTalk[3] == 0)
    end)

    it('registers into the first empty slot and charges the camp fee', function()
        assertRegistered(talk({ choice = 1 }), 1, bahamut.aetheryte.CAMP_BEARDED_ROCK, 500)
        assertRegistered(talk({ slots = { 1280032 }, choice = 2, actorClassId = DRYBONE_WARDEN }),
            2, bahamut.aetheryte.CAMP_DRYBONE, 1000)
    end)

    it('replaces the chosen slot of a full list for the same fee', function()
        for slot = 1, 3 do
            local record = talk({ slots = { 1280032, 1280064, 1280092 }, choice = slot })
            assertRegistered(record, slot, bahamut.aetheryte.CAMP_BEARDED_ROCK, 500)
        end
    end)

    -- The picker's cancel reaches the server as nil, and answer 4 arrives unchanged.
    it('keeps a full list when the replacement is declined', function()
        local full = { 1280032, 1280064, 1280092 }
        assertRefused({ slots = full })
        assertRefused({ slots = full, choice = 4 })
    end)

    it('sends the not-enough-gil message and stores nothing when short', function()
        local record = assertRefused({ choice = 1, gil = 499 })
        assert(#record.messages == 1 and record.messages[1] == bahamut.gameMessage.NOT_ENOUGH_GIL)
        assertRegistered(talk({ choice = 1, gil = 500 }), 1, bahamut.aetheryte.CAMP_BEARDED_ROCK, 500)
    end)

    it('ignores results that do not name an offered slot', function()
        local full = { 1280032, 1280064, 1280092 }
        assertRefused({})
        for _, choice in ipairs({ 0, 2, 4, 5 }) do
            assertRefused({ choice = choice })
        end

        -- A picker that fails to open returns 0.
        assertRefused({ slots = full, choice = 0 })
        assertRefused({ slots = full, choice = 5 })
        assertRefused({ slots = { bahamut.aetheryte.CAMP_BEARDED_ROCK }, choice = 2 })
        assertRefused({ choice = 1, actorClassId = 1000360 })
    end)

    it('leaves a delivery turn-in to the guildleve handler', function()
        local record = talk({ delivery = true, choice = 1 })
        assert(record.defTalk == nil and #record.stored == 0)
    end)
end)

describe('Camp gatewarden talk', function()
    local walkthrough = dofile('scripts/tests/helpers/walkthrough.lua')

    -- Zone and spawn name of every gatewarden, so a per-NPC script cannot hide the camp menu.
    local wardens =
    {
        { 128, 'Didiwai' },
        { 129, 'Ahldoen' },
        { 129, 'Guntard' },
        { 130, 'Brunadier' },
        { 135, 'Lwonjhali' },
        { 143, 'Mildthryth' },
        { 144, 'Panha_Jaab' },
        { 145, 'Momoroto' },
        { 147, 'Firmien' },
        { 148, 'Kleytai' },
        { 150, 'Manine' },
        { 151, 'Ahldwaen' },
        { 152, 'Rdyunbu' },
        { 153, 'Yayamo' },
        { 154, 'Hab' },
        { 170, 'Ludovraint' },
        { 171, 'Doesfolg' },
        { 172, 'Ririgeo' },
        { 173, 'Jdyalani' },
        { 174, 'Caspar' },
        { 190, 'Slafborn' },
        { 190, 'Beltardois' },
    }

    local function openFullList()
        local walk = walkthrough.start({ zoneId = 150, gmLevel = 3 })
        walk.player:seedCharVar('favoredAetheryte1', 1280032)
        walk.player:seedCharVar('favoredAetheryte2', 1280064)
        walk.player:seedCharVar('favoredAetheryte3', 1280092)
        walk.player:sendChat('!addcurrency ' .. bahamut.item.GIL .. ' 1000')
        assert(walk.player:itemCount(bahamut.inventoryLocation.CURRENCY, bahamut.item.GIL) == 1000, 'the gil was not seeded')

        local actorId = assert(bahamut.test.findActorId(150, 'Manine'))
        return walk:trigger(actorId, 'talkDefault'):expectEventFn('defTalk')
    end

    local function assertFavored(walk, first, second, third, gil)
        assert(walk.player:getCharVar('favoredAetheryte1') == first)
        assert(walk.player:getCharVar('favoredAetheryte2') == second)
        assert(walk.player:getCharVar('favoredAetheryte3') == third)
        assert(walk.player:itemCount(bahamut.inventoryLocation.CURRENCY, bahamut.item.GIL) == gil)
    end

    it('replaces the picked destination of a full list', function()
        local walk = openFullList():advanceEvent(2):expectEnd()
        assertFavored(walk, 1280032, bahamut.aetheryte.CAMP_BENTBRANCH, 1280092, 500)
    end)

    local function assertDeclined(result)
        local walk = openFullList():advanceEvent(result):expectEnd()
        assertFavored(walk, 1280032, 1280064, 1280092, 1000)
    end

    it('keeps a full list and the gil when the picker is cancelled', function()
        assertDeclined(nil)
    end)

    it('keeps a full list and the gil on the picker answer 4', function()
        assertDeclined(4)
    end)

    for _, warden in ipairs(wardens) do
        local zoneId, uniqueId = warden[1], warden[2]
        it('opens the camp menu at ' .. uniqueId, function()
            local actorId = assert(bahamut.test.findActorId(zoneId, uniqueId), 'no spawn for ' .. uniqueId)
            walkthrough.start({ zoneId = zoneId })
                :trigger(actorId, 'talkDefault')
                :expectEventFn('defTalk')
                :advanceEvent(0)
                :expectEnd()
        end)
    end
end)
