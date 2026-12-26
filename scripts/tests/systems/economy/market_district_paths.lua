-----------------------------------
-- Spec: Market District Paths
-----------------------------------

describe('market district selection', function()
    dofile('scripts/enum/enpc_class.lua')
    dofile('scripts/enum/zone.lua')
    dofile('scripts/enum/quest.lua')
    dofile('scripts/enum/item.lua')
    dofile('scripts/enum/game_message.lua')
    dofile('scripts/enum/message_type.lua')
    dofile('scripts/globals/market.lua')

    local function loadScript(path, env)
        local chunk = assert(loadfile(path))
        setmetatable(env, { __index = _G })
        setfenv(chunk, env)
        return chunk()
    end

    local function recordingMarket(record)
        record.validations = {}
        return
        {
            cities = bahamut.market.cities,
            districtCount = bahamut.market.districtCount,
            getCityForDistrict = function(region, placeKey)
                local city = bahamut.market.getCityForDistrict(region, placeKey)
                record.validation = { region = region, placeKey = placeKey, city = city }
                record.validations[#record.validations + 1] = record.validation
                return city
            end,
        }
    end

    it('validates all three region and district key ranges', function()
        -- Literal client identities: xivl-decomp:docs/actor/retainer-ward-districts.md
        local cases =
        {
            { 202, 1261, 1280, 1 },
            { 204, 2261, 2280, 2 },
            { 205, 3261, 3280, 3 },
        }
        for _, case in ipairs(cases) do
            assert(bahamut.market.getCityForDistrict(case[1], case[2]) == case[4] and
                bahamut.market.getCityForDistrict(case[1], case[3]) == case[4],
                'both inclusive endpoints must identify the matching city')
            assert(bahamut.market.getCityForDistrict(case[1], case[2] - 1) == nil and
                bahamut.market.getCityForDistrict(case[1], case[3] + 1) == nil,
                'keys immediately outside the district range must be rejected')
        end

        assert(bahamut.market.getCityForDistrict(202, 2261) == nil and
            bahamut.market.getCityForDistrict(204, 3261) == nil and
            bahamut.market.getCityForDistrict(205, 1261) == nil and
            bahamut.market.getCityForDistrict(203, 1261) == nil,
            'a district key must belong to the supplied script region')
        assert(bahamut.market.getCityForDistrict(0, 0) == nil,
            'the bell exit pair must not identify a district')
    end)

    local function runEntrance(selections, menuChoice)
        local record = { menus = 0, ended = 0, selections = 0 }
        local entity = loadScript('scripts/actor_templates/object/MarketEntrance.lua',
            {
                bahamut =
                {
                    market = recordingMarket(record),
                    enpcClass = bahamut.enpcClass,
                    zone = bahamut.zone,
                    quest = bahamut.quest,
                    item = bahamut.item,
                    gameMessage = bahamut.gameMessage,
                    messageType = bahamut.messageType,
                    teleport =
                    {
                        id = { MERCHANTS_WARD = 1 },
                        toMarketWard = function(_player, city) record.destination = city end,
                    },
                },
                Quest = { getByQuestId = function() return nil end },
                getWorldMaster = function() return {} end,
                math = { randomFloat = function() return 0.75 end },
                wait = function() end,
                callClientFunction = function(_player, name, start, count, excluded, ...)
                    if name == 'eventPushChoiceAreaOrQuest' then
                        record.searchCounter = select(2, ...)
                        record.menus = record.menus + 1
                        assert(record.menus <= #selections + 1, 'the market menu must terminate')
                        if menuChoice == 'none' then
                            return nil
                        end

                        return menuChoice or 1093
                    end

                    record.range = { start, count, excluded }
                    record.selections = record.selections + 1
                    return selections[record.selections]
                end,
            })
        entity.onEventStarted(
            {
                getPos = function() return { [4] = bahamut.zone.LIMSA_LOMINSA_230 } end,
                sendGameMessage = function(_player, _recipient, _sender, _message, _type, key)
                    record.messageKey = key
                end,
                sendUserData = function(_player, _kind, _sender, _text, _message, key)
                    record.labelKey = key
                end,
                setCharVar = function(_player, name, value) record.var = { name, value } end,
                getZoneId = function() return bahamut.zone.LIMSA_LOMINSA_230 end,
                setLocalVar = function(_player, name, value) record.opened = { name, value } end,
                endEvent = function() record.ended = record.ended + 1 end,
            },
            { getActorClassId = function() return bahamut.enpcClass.LIMSA_MARKET_WARD_ENTRANCE end },
            'talk')
        return record
    end

    it('rejects start plus count before accepting the last valid entrance key', function()
        local record = runEntrance({ 1281, 1280 })
        assert(record.menus == 2 and record.destination == 1 and record.ended == 1 and
            record.messageKey == 1280 and record.labelKey == 1280,
            '1281 must reopen the menu and 1280 must enter the existing Limsa ward')
        assert(record.var[1] == 'marketDistrict' and record.var[2] == 20,
            'entry must record the district ordinal')
        assert(record.opened[1] == 'itemSearchZone' and record.opened[2] == bahamut.zone.LIMSA_LOMINSA_230,
            'the entrance menu opens the item search in its own zone')
        assert(record.range[1] == 1261 and record.range[2] == 20 and record.range[3] == 0 and
            record.validation.region == 202 and record.validation.placeKey == 1280,
            'entrance selection must use the shared district identities and validator')
    end)

    it('offers the item search counter in the entrance menu', function()
        local record = runEntrance({ 1280 })
        assert(record.searchCounter == true, 'the menu must show the item search counter')
    end)

    it('validates zero and negative entrance replies before returning to the menu', function()
        for _, reply in ipairs({ 0, -3 }) do
            local record = runEntrance({ reply, 1280 })
            assert(record.menus == 2 and record.selections == 2 and record.ended == 1 and
                record.validations[1] ~= nil and
                record.validations[1].placeKey == reply and record.validations[1].city == nil and
                record.validation.city == 1 and record.messageKey == 1280,
                'zero and cancel must reopen the entrance menu before a valid selection')
        end
    end)

    it('ends the event once when the entrance menu returns nothing', function()
        local record = runEntrance({}, 'none')
        assert(record.menus == 1 and record.ended == 1 and record.destination == nil,
            'a nil reply must close the menu instead of asking again')
    end)

    local function runBell(region, placeKey)
        local record = { menus = 0, ended = 0, despawned = 0 }
        local npc = {}
        local entity = loadScript('scripts/actor_templates/object/RetainerFurniture.lua',
            {
                bahamut = { market = recordingMarket(record) },
                callClientFunction = function(_player, name, ...)
                    if name == 'eventPushStepOpenRetainerMenu' then
                        return 1
                    elseif name == 'eventTalkRetainerMenu' then
                        record.menus = record.menus + 1
                        assert(record.menus == 1, 'district selection must finish the bell event')
                        return 8
                    elseif name == 'eventTalkSelectBazaarStreet' then
                        record.count = (...)
                        return region, placeKey
                    end
                end,
            })
        -- No travel, dispatch, or persistence APIs: using one fails this fixture.
        entity.onEventStarted(
            {
                spawnRetainer = function() return {} end,
                despawnRetainer = function() record.despawned = record.despawned + 1 end,
                endEvent = function() record.ended = record.ended + 1 end,
            }, npc, 'talk')
        return record
    end

    it('accepts the confirmed bell district pair without changing its destination', function()
        local record = runBell(204, 2264)
        assert(record.validation.region == 204 and record.validation.placeKey == 2264 and
            record.validation.city == 2 and record.count == 20 and
            record.despawned == 1 and record.ended == 1,
            'the bell must validate both confirmed operands and clean up without travel')
    end)

    it('ends bell exits and rejects mismatched or out of range district pairs', function()
        for _, pair in ipairs({ { 0, 0 }, { 202, 2261 }, { 204, 2281 }, { 205, 3260 } }) do
            local record = runBell(pair[1], pair[2])
            assert(record.validation.region == pair[1] and record.validation.placeKey == pair[2] and
                record.validation.city == nil and record.despawned == 1 and record.ended == 1,
                'exit and invalid district pairs must be validated and end without state changes')
        end
    end)
end)
