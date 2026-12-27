-----------------------------------
-- Spec: Currency and Shop Paths
-----------------------------------

describe('currency and shop production paths', function()
    -- Actor fixtures use the production enum tables in their restricted sandboxes.
    dofile('scripts/enum/music.lua')
    dofile('scripts/enum/item.lua')
    dofile('scripts/enum/zone.lua')
    dofile('scripts/enum/actor_state.lua')
    dofile('scripts/enum/grand_company.lua')
    dofile('scripts/enum/enpc_class.lua')
    dofile('scripts/enum/quest.lua')
    dofile('scripts/enum/message_type.lua')
    dofile('scripts/enum/game_message.lua')
    dofile('scripts/enum/spawn.lua')
    dofile('scripts/enum/chocobo.lua')
    dofile('scripts/globals/market.lua')
    dofile('scripts/utils/event_actor.lua')

    local function loadScript(path, additions)
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print', 'assert',
                'setmetatable', 'getmetatable', 'unpack',
            }) do
            env[name] = _G[name]
        end

        for name, value in pairs(additions or {}) do
            env[name] = value
        end

        if path == 'scripts/actor_templates/object/MarketEntrance.lua' then
            env.bahamut.market = bahamut.market
        end

        if path == 'scripts/actor_templates/populace/PopulaceChocoboLender.lua' or
            path == 'scripts/actor_templates/populace/PopulaceCompanyWarp.lua' or
            path == 'scripts/actor_templates/object/MarketEntrance.lua' then
            local teleportData = assert(loadfile('scripts/data/teleports.lua'))
            setfenv(teleportData, env)
            teleportData()
            local teleports = assert(loadfile('scripts/globals/teleports.lua'))
            setfenv(teleports, env)
            teleports()
        end

        if path == 'scripts/actor_templates/populace/PopulaceChocoboLender.lua' then
            env.bahamut.chocobo = bahamut.chocobo
            env.bahamut.grandCompany = bahamut.grandCompany
            env.Quest = Quest
        end

        setfenv(chunk, env)
        return chunk(), env
    end

    it('reads Gil from the currency package for chocobo rental eligibility', function()
        local gilItemId = nil
        local menuHasFunds = nil
        local bahamutTable =
        {
            enpcClass = bahamut.enpcClass,
            quest = bahamut.quest,
            item = bahamut.item,
            zone = bahamut.zone,
            actorState = bahamut.actorState,
            musicMode = bahamut.musicMode,
            musicSong = bahamut.musicSong,
            inventoryLocation = { CURRENCY = 99, KEYITEMS = 100 },
            spawn = { CHOCOBO_GET = 1, NO_ANIM = 2, CHOCOBO_RENTAL = 3 },
        }
        local entity = loadScript(
            'scripts/actor_templates/populace/PopulaceChocoboLender.lua',
            {
                bahamut = bahamutTable,
                callClientFunction = function(_player, name, ...)
                    local args = { ... }
                    if name == 'eventAskMainMenu' then
                        menuHasFunds = args[3]
                        return 0
                    end
                end,
                getWorldManager = function() return {} end,
            })
        local player =
        {
            hasChocobo = true,
            getClassLevel = function() return 10 end,
            getChocoboAppearance = function() return 1 end,
            getItemPackage = function(_self, packageId)
                if packageId == bahamutTable.inventoryLocation.CURRENCY then
                    return
                    {
                        getItemCount = function(_package, itemId)
                            gilItemId = itemId
                            return 900
                        end,
                    }
                end

                return { hasItem = function() return true end }
            end,
            endEvent = function() end,
        }

        local npc = { getActorClassId = function() return 1500006 end }
        entity.onEventStarted(player, npc, 'talk')

        assert(gilItemId == bahamut.item.GIL, 'rental eligibility should read the Gil item')
        assert(menuHasFunds == true, '900 Gil should satisfy the 800 Gil rental price')
    end)

    it('starts a paid chocobo rental before charging exactly 800 Gil', function()
        local calls = {}
        local zoneArgs = nil
        local bahamutTable =
        {
            enpcClass = bahamut.enpcClass,
            quest = bahamut.quest,
            item = bahamut.item,
            zone = bahamut.zone,
            actorState = bahamut.actorState,
            musicMode = bahamut.musicMode,
            musicSong = bahamut.musicSong,
            inventoryLocation = { CURRENCY = 99, KEYITEMS = 100 },
            spawn = { CHOCOBO_GET = 1, NO_ANIM = 2, CHOCOBO_RENTAL = 3 },
        }
        local entity = loadScript(
            'scripts/actor_templates/populace/PopulaceChocoboLender.lua',
            {
                bahamut = bahamutTable,
                callClientFunction = function(_player, name, ...)
                    if name == 'eventAskMainMenu' then
                        return 5
                    end
                end,
                getWorldManager = function()
                    return
                    {
                        changeZone = function(_manager, ...)
                            zoneArgs = { ... }
                            calls[#calls + 1] = { 'zone' }
                        end,
                    }
                end,
            })
        local player =
        {
            hasChocobo = true,
            getClassLevel = function() return 10 end,
            getChocoboAppearance = function() return 1 end,
            getItemPackage = function(_self, packageId)
                if packageId == bahamutTable.inventoryLocation.CURRENCY then
                    return
                    {
                        getItemCount = function() return 900 end,
                        removeItem = function(_package, itemId, quantity)
                            calls[#calls + 1] = { 'remove', itemId, quantity }
                        end,
                    }
                end

                return { hasItem = function() return true end }
            end,
            changeMusic = function(_self, mode, musicId)
                calls[#calls + 1] = { 'music', musicId, mode }
            end,
            startChocoboRental = function(_self, minutes)
                calls[#calls + 1] = { 'rental', minutes }
            end,
            setMountState = function() calls[#calls + 1] = { 'mount' } end,
            changeSpeed = function() calls[#calls + 1] = { 'speed' } end,
            changeState = function() calls[#calls + 1] = { 'state' } end,
            endEvent = function() calls[#calls + 1] = { 'end' } end,
            getPos = function() return { [0] = 0, 0, 0, 0, 0 } end,
        }

        entity.onEventStarted(player, { getActorClassId = function() return 1500006 end }, 'talk')

        assert(calls[1][1] == 'rental' and calls[1][2] == 10,
            'paid rental should save the ten-minute rental before the fee is charged')
        assert(calls[2][1] == 'remove' and calls[2][2] == bahamut.item.GIL and calls[2][3] == 800,
            'paid rental should remove exactly 800 Gil')
        assert(calls[3][1] == 'music' and calls[3][2] == 64 and calls[3][3] == bahamut.musicMode.FADE_IN,
            'paid rental should select rental music')
        assert(calls[4][1] == 'mount',
            'paid rental should mount after the rental and fee')
        assert(zoneArgs[1] == player and zoneArgs[9] == bahamut.zone.LOWER_LA_NOSCEA and
            zoneArgs[2] == nil and zoneArgs[3] == 0 and zoneArgs[4] == 3 and
            zoneArgs[5] == -6.032 and zoneArgs[6] == 46.356 and zoneArgs[7] == 132.572 and zoneArgs[8] == 3.034,
            'paid rental should preserve zone-first order, authored position, rotation, and spawn')
    end)

    it('does not charge or mount when paid chocobo rental funds are insufficient', function()
        local removed = false
        local mounted = false
        local ended = false
        local bahamutTable =
        {
            enpcClass = bahamut.enpcClass,
            quest = bahamut.quest,
            item = bahamut.item,
            zone = bahamut.zone,
            actorState = bahamut.actorState,
            musicMode = bahamut.musicMode,
            musicSong = bahamut.musicSong,
            inventoryLocation = { CURRENCY = 99, KEYITEMS = 100 },
            spawn = { CHOCOBO_GET = 1, NO_ANIM = 2, CHOCOBO_RENTAL = 3 },
        }
        local entity = loadScript(
            'scripts/actor_templates/populace/PopulaceChocoboLender.lua',
            {
                bahamut = bahamutTable,
                callClientFunction = function(_player, name, ...)
                    if name == 'eventAskMainMenu' then
                        return 5
                    end
                end,
                getWorldManager = function() return {} end,
            })
        local player =
        {
            hasChocobo = true,
            getClassLevel = function() return 10 end,
            getChocoboAppearance = function() return 1 end,
            getItemPackage = function(_self, packageId)
                if packageId == bahamutTable.inventoryLocation.CURRENCY then
                    return
                    {
                        getItemCount = function() return 799 end,
                        removeItem = function() removed = true end,
                    }
                end

                return { hasItem = function() return true end }
            end,
            startChocoboRental = function() error('insufficient funds must not start rental') end,
            setMountState = function() mounted = true end,
            endEvent = function() ended = true end,
        }

        entity.onEventStarted(player, { getActorClassId = function() return 1500006 end }, 'talk')

        assert(not removed, 'insufficient funds must not remove Gil')
        assert(not mounted, 'insufficient funds must not mount')
        assert(ended, 'insufficient funds should still end the event')
    end)

    -- Runs the chocobo lender talk against a recording player. options:
    -- classId, hasChocobo, held (set of key item ids), menu, nameResponse,
    -- funds, levels (by class id), company, appearance, mountState,
    -- bardingCode (the menu's second result),
    -- issue (the player:claimChocoboIssuance result, or a function of its arguments).
    local function runChocoboLender(options)
        local record =
        {
            menuArgs = nil,
            issueCalls = {},
            clientCalls = {},
            legacyCalls = {},
            mounted = false,
            ended = false,
            zoneArgs = nil,
            rentals = 0,
            charged = 0,
            appearances = {},
            mountStates = {},
            actorStates = {},
            mountCalls = {},
        }
        local bahamutTable =
        {
            enpcClass = bahamut.enpcClass,
            quest = bahamut.quest,
            item = bahamut.item,
            zone = bahamut.zone,
            actorState = bahamut.actorState,
            musicMode = bahamut.musicMode,
            musicSong = bahamut.musicSong,
            inventoryLocation = { CURRENCY = 99, KEYITEMS = 100 },
            spawn = { CHOCOBO_GET = 1, NO_ANIM = 2, CHOCOBO_RENTAL = 3 },
        }
        local entity = loadScript(
            'scripts/actor_templates/populace/PopulaceChocoboLender.lua',
            {
                bahamut = bahamutTable,
                callClientFunction = function(_player, name, ...)
                    record.clientCalls[#record.clientCalls + 1] = name
                    if name == 'eventAskMainMenu' then
                        record.menuArgs = { ... }
                        return options.menu, options.bardingCode
                    elseif name == 'eventSetChocoboName' then
                        return options.nameResponse
                    end
                end,
                getWorldManager = function()
                    return { changeZone = function(_manager, ...) record.zoneArgs = { ... } end }
                end,
            })
        local held = options.held or {}
        local player =
        {
            hasChocobo = options.hasChocobo == true,
            gcCurrent = options.company or 0,
            hasQuest = function() return false end,
            getClassLevel = function(_self, classId)
                return (options.levels or {})[classId] or 0
            end,
            getChocoboAppearance = function() return options.appearance or 0 end,
            setChocoboAppearance = function(_self, code)
                record.appearances[#record.appearances + 1] = code
            end,
            getMountState = function() return options.mountState or 0 end,
            getPos = function() return options.position or { [0] = 0, 0, 0, 0, 0 } end,
            startChocoboRental = function() record.rentals = record.rentals + 1 end,
            getItemPackage = function(_self, packageId)
                if packageId == bahamutTable.inventoryLocation.CURRENCY then
                    return
                    {
                        getItemCount = function() return options.funds or 0 end,
                        removeItem = function() record.charged = record.charged + 1 end,
                    }
                end

                return
                {
                    hasItem = function(_package, itemId) return held[itemId] == true end,
                    addItem = function() record.legacyCalls[#record.legacyCalls + 1] = 'addItem' end,
                    removeItem = function() record.legacyCalls[#record.legacyCalls + 1] = 'removeItem' end,
                }
            end,
            claimChocoboIssuance = function(_self, ...)
                record.issueCalls[#record.issueCalls + 1] = { ... }
                if type(options.issue) == 'function' then
                    return options.issue(...)
                end

                return options.issue
            end,
            changeMusic = function() end,
            setMountState = function(_self, state)
                record.mounted = true
                record.mountStates[#record.mountStates + 1] = state
                record.mountCalls[#record.mountCalls + 1] = { 'mount', state }
            end,
            changeSpeed = function() end,
            changeState = function(_self, state)
                record.actorStates[#record.actorStates + 1] = state
                record.mountCalls[#record.mountCalls + 1] = { 'state', state }
            end,
            endEvent = function() record.ended = true end,
        }

        entity.onEventStarted(player, { getActorClassId = function() return options.classId end }, 'talk')
        return record
    end

    local function hasClientCall(record, name)
        for _, called in ipairs(record.clientCalls) do
            if called == name then return true end
        end

        return false
    end

    it('issues the personal chocobo as one native outcome and mounts only after it applies', function()
        local record = runChocoboLender(
            {
                classId = bahamut.enpcClass.ISLEEN,
                held = { [bahamut.item.STORM_CHOCOBO_ISSUANCE] = true },
                menu = 1,
                nameResponse = 'Boko',
                issue = { applied = true, error = '' },
            })

        assert(record.menuArgs[4] == true, 'the held own-company issuance should offer the issuance entry')
        assert(#record.issueCalls == 1, 'issuance should make exactly one native issue call')
        local call = record.issueCalls[1]
        assert(call[1] == bahamut.item.STORM_CHOCOBO_ISSUANCE and call[2] == 1 and call[3] == 'Boko',
            'the native call should carry the lender issuance, starting appearance and typed name')
        assert(#record.legacyCalls == 0,
            'issuance must not use the separate grant, add and remove sequence')
        assert(hasClientCall(record, 'eventAfterChocoboName'), 'an applied issue should play the after-name talk')
        assert(record.mounted, 'an applied issue should mount the new chocobo')
        assert(record.zoneArgs ~= nil and record.zoneArgs[9] == bahamut.zone.LOWER_LA_NOSCEA and
            record.zoneArgs[4] == 1 and record.zoneArgs[5] == -6.032 and record.zoneArgs[6] == 46.356 and
            record.zoneArgs[7] == 132.572 and record.zoneArgs[8] == 3.034,
            'an applied issue should preserve zone-first order, authored position, rotation, and spawn')
    end)

    it('sends each lender its own company issuance starting appearance', function()
        local cases =
        {
            { bahamut.enpcClass.ISLEEN,   bahamut.item.STORM_CHOCOBO_ISSUANCE,   1 },
            { bahamut.enpcClass.FRUHDHEM, bahamut.item.SERPENT_CHOCOBO_ISSUANCE, 31 },
            { bahamut.enpcClass.RURURAJI, bahamut.item.FLAME_CHOCOBO_ISSUANCE,   61 },
        }
        for _, case in ipairs(cases) do
            local record = runChocoboLender(
                {
                    classId = case[1],
                    held = { [case[2]] = true },
                    menu = 1,
                    nameResponse = 'Boko',
                    issue = { applied = true, error = '' },
                })
            assert(#record.issueCalls == 1 and record.issueCalls[1][1] == case[2] and record.issueCalls[1][2] == case[3],
                'each lender should issue its own company issuance and starting appearance')
        end
    end)

    it('offers the issuance only for the lender own company issuance without a chocobo', function()
        local lenders =
        {
            { bahamut.enpcClass.ISLEEN,   bahamut.item.STORM_CHOCOBO_ISSUANCE },
            { bahamut.enpcClass.FRUHDHEM, bahamut.item.SERPENT_CHOCOBO_ISSUANCE },
            { bahamut.enpcClass.RURURAJI, bahamut.item.FLAME_CHOCOBO_ISSUANCE },
        }
        local issuances =
        {
            bahamut.item.STORM_CHOCOBO_ISSUANCE,
            bahamut.item.SERPENT_CHOCOBO_ISSUANCE,
            bahamut.item.FLAME_CHOCOBO_ISSUANCE,
        }
        for _, lender in ipairs(lenders) do
            for _, issuance in ipairs(issuances) do
                local record = runChocoboLender(
                    { classId = lender[1], held = { [issuance] = true }, menu = 0 })
                assert(record.menuArgs[4] == (issuance == lender[2]),
                    'only the lender own company issuance should offer the issuance entry')
            end

            local none = runChocoboLender({ classId = lender[1], held = {}, menu = 0 })
            assert(none.menuArgs[4] == false, 'a player without any issuance must not be offered one')

            local owner = runChocoboLender(
                { classId = lender[1], hasChocobo = true, held = { [lender[2]] = true }, menu = 0 })
            assert(owner.menuArgs[4] == false, 'a player who owns a chocobo must not be offered an issuance')
        end
    end)

    it('sends the highest class level and refuses a rental below level 10', function()
        for _, case in ipairs({ { level = 9, rentals = 0 }, { level = 10, rentals = 1 } }) do
            local record = runChocoboLender(
                {
                    classId = bahamut.enpcClass.ISLEEN,
                    funds = 800,
                    levels = { [bahamut.classId.PUG] = 3, [bahamut.classId.MIN] = case.level },
                    menu = 5,
                })
            assert(record.menuArgs[2] == case.level, 'the menu should carry the highest class level')
            assert(record.rentals == case.rentals and record.charged == case.rentals,
                'a rental and its fee require a level 10 class')
            assert(record.mounted == (case.rentals == 1) and record.ended,
                'only an eligible rental mounts and the event always ends')
        end
    end)

    local function changeBarding(options)
        return runChocoboLender(
            {
                classId = bahamut.enpcClass.ISLEEN,
                hasChocobo = options.hasChocobo ~= false,
                company = options.company or bahamut.grandCompany.TWIN_ADDER,
                held = options.held,
                appearance = options.appearance or bahamut.chocobo.GRIDANIA1,
                mountState = options.mountState,
                menu = 3,
                bardingCode = options.code,
            })
    end

    it('saves a barding the player holds for their own company', function()
        local cases =
        {
            { bahamut.grandCompany.MAELSTROM,       bahamut.item.LOMINSAN_HALF_BARDING,  2 },
            { bahamut.grandCompany.TWIN_ADDER,      bahamut.item.GRIDANIAN_BARDING,      33 },
            { bahamut.grandCompany.IMMORTAL_FLAMES, bahamut.item.ULDAHN_CRESTED_BARDING, 64 },
        }
        for _, case in ipairs(cases) do
            local record = changeBarding(
                { company = case[1], appearance = case[3] - 1, held = { [case[2]] = true }, code = case[3] })
            assert(record.menuArgs[7] == case[3] - 1, 'the menu should carry the stored appearance')
            assert(#record.appearances == 1 and record.appearances[1] == case[3], 'the chosen code should be saved')
            assert(#record.mountStates == 0, 'saving must not mount a player on foot')
            assert(hasClientCall(record, 'eventTalkStepBreak') and record.ended, 'the talk should be closed')
        end
    end)

    it('saves the company base code without a barding item', function()
        local record = changeBarding({ appearance = 32, held = {}, code = bahamut.chocobo.GRIDANIA1 })
        assert(#record.appearances == 1 and record.appearances[1] == bahamut.chocobo.GRIDANIA1,
            'the base code removes the barding')
    end)

    it('takes a rider out of the mounted state before the grade packet is sent again', function()
        local record = changeBarding(
            { held = { [bahamut.item.GRIDANIAN_HALF_BARDING] = true }, code = 32, mountState = 1 })
        local calls = record.mountCalls
        assert(#calls == 3, 'a rider should be republished once')
        assert(calls[1][1] == 'state' and calls[1][2] == bahamut.actorState.PASSIVE and
            calls[2][1] == 'mount' and calls[2][2] == 1 and
            calls[3][1] == 'state' and calls[3][2] == bahamut.actorState.MOUNTED,
            'the rider should leave the mounted state, get the grade packet and mount again')
    end)

    it('sends the menu only an appearance in the company barding set', function()
        local bases =
        {
            [0] = bahamut.chocobo.LIMSA1,
            [bahamut.grandCompany.MAELSTROM] = bahamut.chocobo.LIMSA1,
            [bahamut.grandCompany.TWIN_ADDER] = bahamut.chocobo.GRIDANIA1,
            [bahamut.grandCompany.IMMORTAL_FLAMES] = bahamut.chocobo.ULDAH1,
        }
        for company, base in pairs(bases) do
            for stored = 0, 65 do
                local record = runChocoboLender(
                    {
                        classId = bahamut.enpcClass.FRUHDHEM,
                        hasChocobo = true,
                        company = company,
                        appearance = stored,
                        menu = 0,
                    })
                local inSet = stored >= base and stored <= base + 3
                assert(record.menuArgs[7] == (inSet and stored or base),
                    'company ' .. company .. ' was sent an unusable code for stored ' .. stored)
                assert(#record.appearances == 0, 'opening the menu must not change the stored code')
            end
        end
    end)

    it('refuses a barding code the player cannot wear', function()
        local held = { [bahamut.item.GRIDANIAN_HALF_BARDING] = true, [bahamut.item.LOMINSAN_HALF_BARDING] = true }
        -- Unheld, another company, past the set, no choice and a fraction.
        for _, code in ipairs({ 33, 2, 35, 0, 32.5 }) do
            local record = changeBarding({ held = held, code = code })
            assert(#record.appearances == 0, 'refused code saved: ' .. tostring(code))
            assert(record.ended, 'a refused code should still end the event')
        end

        assert(#changeBarding({ held = held }).appearances == 0, 'a missing code must not be saved')
        assert(#changeBarding({ held = held, code = 32, hasChocobo = false }).appearances == 0,
            'a player without a chocobo has no barding to change')
    end)

    it('refuses a crafted summon reply from a non-owner', function()
        local record = runChocoboLender(
            { classId = bahamut.enpcClass.ISLEEN, hasChocobo = false, held = {}, menu = 2 })
        assert(record.menuArgs[5] == false, 'the menu should not offer a personal bird to a non-owner')
        assert(record.ended and not record.mounted and record.zoneArgs == nil,
            'a crafted summon reply must end the event without mounting or teleporting')
        assert(#record.issueCalls == 0, 'summoning must not issue a personal bird')
    end)

    it('refuses an issuance menu choice that the menu did not offer', function()
        for _, case in ipairs(
            {
                { classId = bahamut.enpcClass.ISLEEN, hasChocobo = false, held = {} },
                { classId = bahamut.enpcClass.ISLEEN, hasChocobo = false,
                    held = { [bahamut.item.SERPENT_CHOCOBO_ISSUANCE] = true },
                },
                { classId = bahamut.enpcClass.FRUHDHEM, hasChocobo = true,
                    held = { [bahamut.item.SERPENT_CHOCOBO_ISSUANCE] = true },
                },
            }) do
            local record = runChocoboLender(
                {
                    classId = case.classId,
                    hasChocobo = case.hasChocobo,
                    held = case.held,
                    menu = 1,
                    nameResponse = 'Boko',
                    issue = { applied = true, error = '' },
                })
            assert(#record.issueCalls == 0, 'an unoffered issuance choice must not reach the native call')
            assert(not hasClientCall(record, 'eventSetChocoboName'), 'an unoffered issuance choice must not ask for a name')
            assert(hasClientCall(record, 'eventTalkStepBreak') and record.ended and not record.mounted,
                'an unoffered issuance choice should step-break, end the event and not mount')
        end
    end)

    it('treats an empty or missing chocobo name as a cancel', function()
        for _, response in ipairs({ '', false }) do
            local record = runChocoboLender(
                {
                    classId = bahamut.enpcClass.ISLEEN,
                    held = { [bahamut.item.STORM_CHOCOBO_ISSUANCE] = true },
                    menu = 1,
                    nameResponse = response ~= false and response or nil,
                    issue = { applied = true, error = '' },
                })
            assert(#record.issueCalls == 0, 'a cancelled name must not issue')
            assert(hasClientCall(record, 'eventCancelChocoboName') and hasClientCall(record, 'eventTalkStepBreak'),
                'a cancelled name should play the cancel and step-break talk')
            assert(record.ended and not record.mounted, 'a cancelled name should end the event without mounting')
        end
    end)

    it('rejects a non-string chocobo name without issuing', function()
        for _, response in ipairs({ 7, true, {} }) do
            local record = runChocoboLender(
                {
                    classId = bahamut.enpcClass.ISLEEN,
                    held = { [bahamut.item.STORM_CHOCOBO_ISSUANCE] = true },
                    menu = 1,
                    nameResponse = response,
                    issue = { applied = true, error = '' },
                })
            assert(#record.issueCalls == 0, 'a non-string name must not reach the native call')
            assert(hasClientCall(record, 'eventTalkStepBreak') and record.ended and not record.mounted,
                'a non-string name should step-break, end the event and not mount')
        end
    end)

    it('step-breaks without mounting or teleporting when the native issue is refused', function()
        for _, outcome in ipairs(
            {
                { applied = false, error = 'invalid_name' },
                { applied = false, error = 'missing_issuance' },
                { applied = false, error = 'unknown' },
            }) do
            local record = runChocoboLender(
                {
                    classId = bahamut.enpcClass.ISLEEN,
                    held = { [bahamut.item.STORM_CHOCOBO_ISSUANCE] = true },
                    menu = 1,
                    nameResponse = 'Boko',
                    issue = outcome,
                })
            assert(#record.issueCalls == 1, 'a refused issue still makes one native call')
            assert(not hasClientCall(record, 'eventAfterChocoboName'), 'a refused issue must not play the after-name talk')
            assert(hasClientCall(record, 'eventTalkStepBreak') and record.ended,
                'a refused issue should step-break and end the event')
            assert(not record.mounted and record.zoneArgs == nil, 'a refused issue must not mount or teleport')
        end
    end)

    it('reloads a rental from a stop without a city exit where the player stands', function()
        local record = runChocoboLender(
            {
                classId = bahamut.enpcClass.LDHAKYA,
                menu = 5,
                funds = 800,
                levels = { [bahamut.classId.MIN] = 10 },
                position = { [0] = -2199, [1] = 14.2, [2] = -432, [3] = 0.5, [4] = 172 },
            })

        assert(record.rentals == 1 and record.charged == 1 and record.mounted and record.ended,
            'the rental should start, charge, mount, and end the event')
        local args = record.zoneArgs
        assert(args ~= nil and args[2] == nil and args[3] == 0 and args[4] == 3 and
            args[5] == -2199 and args[6] == 14.2 and args[7] == -432 and args[8] == 0.5 and
            args[9] == bahamut.zone.WESTERN_THANALAN,
            'the arrival should keep the position, facing, and zone with the rental spawn')
    end)

    it('sends all three chocobo lender city tuples through the native zone-first call', function()
        local cases =
        {
            { 1500006,                    bahamut.zone.LOWER_LA_NOSCEA,  -6.032,  46.356,  132.572,  3.034 },
            { 1500061,                    bahamut.zone.CENTRAL_SHROUD,   333.271, 5.889,   -943.275, 0.794 },
            { bahamut.enpcClass.RURURAJI, bahamut.zone.CENTRAL_THANALAN, -26.088, 181.846, -79.438,  2.579 },
        }

        for _, expected in ipairs(cases) do
            local zoneArgs = nil
            local bahamutTable =
            {
                enpcClass = bahamut.enpcClass,
                quest = bahamut.quest,
                item = bahamut.item,
                zone = bahamut.zone,
                actorState = bahamut.actorState,
                musicMode = bahamut.musicMode,
                musicSong = bahamut.musicSong,
                inventoryLocation = { CURRENCY = 99, KEYITEMS = 100 },
                spawn = { CHOCOBO_GET = 1, NO_ANIM = 2, CHOCOBO_RENTAL = 3 },
            }
            local entity = loadScript(
                'scripts/actor_templates/populace/PopulaceChocoboLender.lua',
                {
                    bahamut = bahamutTable,
                    callClientFunction = function(_player, name)
                        if name == 'eventAskMainMenu' then return 2 end
                    end,
                    getWorldManager = function()
                        return { changeZone = function(_manager, ...) zoneArgs = { ... } end }
                    end,
                })
            local player =
            {
                hasChocobo = true,
                hasQuest = function() return false end,
                getClassLevel = function() return 1 end,
                getChocoboAppearance = function() return 1 end,
                getItemPackage = function(_self, packageId)
                    if packageId == bahamutTable.inventoryLocation.CURRENCY then
                        return { getItemCount = function() return 0 end }
                    end

                    return { hasItem = function() return true end }
                end,
                changeMusic = function() end,
                setMountState = function() end,
                changeSpeed = function() end,
                changeState = function() end,
                endEvent = function() end,
            }

            entity.onEventStarted(player, { getActorClassId = function() return expected[1] end }, 'talk')
            assert(zoneArgs[1] == player and zoneArgs[9] == expected[2] and zoneArgs[2] == nil and
                zoneArgs[3] == 0 and zoneArgs[4] == bahamutTable.spawn.NO_ANIM and
                zoneArgs[5] == expected[3] and zoneArgs[6] == expected[4] and
                zoneArgs[7] == expected[5] and zoneArgs[8] == expected[6],
                'each city tuple should preserve its destination, XYZ, rotation, and NO_ANIM spawn')
        end
    end)

    it('publishes chocobo appearance through the existing mount-state operation', function()
        local calls = {}
        local entity = loadScript(
            'scripts/actor_templates/populace/PopulaceChocoboLender.lua',
            {
                bahamut =
                {
                    item = bahamut.item,
                    enpcClass = bahamut.enpcClass,
                    zone = bahamut.zone,
                    actorState = bahamut.actorState,
                    musicMode = bahamut.musicMode,
                    musicSong = bahamut.musicSong,
                    messageType = bahamut.messageType,
                    gameMessage = bahamut.gameMessage,
                    inventoryLocation = { CURRENCY = 99, KEYITEMS = 100 },
                    spawn = { CHOCOBO_GET = 1, NO_ANIM = 2, CHOCOBO_RENTAL = 3 },
                },
            })
        local player =
        {
            changeMusic = function(_self, mode, value) calls[#calls + 1] = { 'music', value, mode } end,
            setMountState = function(_self, value) calls[#calls + 1] = { 'mount', value } end,
            changeSpeed = function(_self, ...)
                calls[#calls + 1] = { 'speed', ... }
            end,
            changeState = function(_self, value)
                calls[#calls + 1] = { 'state', value }
            end,
        }

        entity.mountChocobo(player, false)

        assert(calls[1][1] == 'music' and calls[1][2] == 83 and calls[1][3] == bahamut.musicMode.FADE_IN,
            'owned chocobo mounting should select music 83')
        assert(calls[2][1] == 'mount' and calls[2][2] == 1,
            'setMountState(1) should publish the mount appearance')
        assert(calls[3][1] == 'speed' and calls[3][2] == 0.0 and
            calls[3][3] == 5.0 and calls[3][4] == 10.0 and
            calls[3][5] == 10.0,
            'mounting should apply the chocobo movement profile')
        assert(calls[4][1] == 'state' and calls[4][2] == bahamut.actorState.MOUNTED,
            'mounting should enter the mounted actor state')
        assert(#calls == 4, 'mounting should make only the four required state changes')
    end)

    -- Runs the Gagaroon marketeer for an Immortal Flames member. replies answers
    -- each client function in turn. The calls made and the purchases are returned.
    local function runMarketeer(replies, hasCoin)
        local calls = {}
        local purchases = {}
        local entity = loadScript(
            'scripts/actor_templates/populace/PopulaceBlackMarketeer.lua',
            {
                bahamut =
                {
                    enpcClass = bahamut.enpcClass,
                    item = bahamut.item,
                    grandCompany = { sealItem = bahamut.grandCompany.sealItem },
                    inventoryLocation = { NORMAL = 0, KEYITEMS = 1, CURRENCY = 2 },
                    shop =
                    {
                        purchaseItem = function(_, location, itemId, quantity, quality, price, currency)
                            calls[#calls + 1] = 'purchase'
                            purchases[#purchases + 1] =
                            {
                                location = location,
                                itemId = itemId,
                                quantity = quantity,
                                quality = quality,
                                price = price,
                                currency = currency,
                            }
                        end,
                    },
                },
                callClientFunction = function(_player, name)
                    calls[#calls + 1] = name
                    local reply = table.remove(replies[name] or {}, 1)
                    if name:find('MenuAsk$') then
                        return 0, reply
                    end

                    return reply
                end,
            })
        local player =
        {
            gcCurrent = 3,
            getItemPackage = function() return { hasItem = function() return hasCoin end } end,
            endEvent = function() end,
        }
        entity.onEventStarted(player, { getActorClassId = function() return bahamut.enpcClass.GAGAROON end })
        return table.concat(calls, ' '), purchases
    end

    it('charges the marketeer gil price from gil and the seal price from seals', function()
        local rows =
        {
            { row = 2001, gil = 10000,  seal = 100,  location = 0 },
            { row = 2101, gil = 150000, seal = 1500, location = 0 },
            { row = 2301, gil = 400000, seal = 4000, location = 1 },
        }
        for _, expected in ipairs(rows) do
            local _, gil = runMarketeer(
                { eventAskMainMenu = { 1 }, eventGilShopMenuAsk = { expected.row } })
            assert(#gil == 1 and gil[1].price == expected.gil and gil[1].currency == bahamut.item.GIL and
                gil[1].quantity == 1 and gil[1].location == expected.location,
                'wrong gil purchase for row ' .. expected.row)

            local _, seal = runMarketeer(
                { eventAskMainMenu = { 2 }, eventSealShopMenuAsk = { expected.row } })
            assert(#seal == 1 and seal[1].price == expected.seal and
                seal[1].currency == bahamut.grandCompany.sealItem[3] and
                seal[1].quantity == 1 and seal[1].location == expected.location,
                'wrong seal purchase for row ' .. expected.row)
        end
    end)

    it('closes the marketeer shop widget on every rejected row', function()
        for _, kind in ipairs({ { menu = 1, name = 'eventGilShopMenu' }, { menu = 2, name = 'eventSealShopMenu' } }) do
            -- 3001 is an Ul'dah row, which Gagaroon's city refuses.
            for _, row in ipairs({ 3001, 9999 }) do
                local calls = runMarketeer(
                    { eventAskMainMenu = { kind.menu }, [kind.name .. 'Ask'] = { row } })
                assert(calls:find(kind.name .. 'Ask ' .. kind.name .. 'Close eventTalkBye', 1, true),
                    'a rejected row must close the widget without a purchase: ' .. calls)
            end
        end
    end)

    it('opens the chosen marketeer shop for a coin holder who keeps the coin', function()
        for _, kind in ipairs({ { menu = 1, name = 'eventGilShopMenu' }, { menu = 2, name = 'eventSealShopMenu' } }) do
            local calls = runMarketeer(
                {
                    eventSellItemAsk = { 1 },
                    eventAskMainMenu = { kind.menu },
                    [kind.name .. 'Ask'] = { 0 },
                }, true)
            assert(calls:find('eventAskMainMenu ' .. kind.name .. 'Open ' .. kind.name .. 'Ask ' ..
                kind.name .. 'Close', 1, true), 'the menu reply must open the shop: ' .. calls)
        end
    end)

    it('ends the bed event after sitting and before logout or quit', function()
        for _, choice in ipairs({ 2, 3, 1, 4 }) do
            local calls = {}
            local entity = loadScript(
                'scripts/actor_templates/object/ObjectBed.lua',
                {
                    bahamut =
                    {
                        actorState = bahamut.actorState,
                        innDream = { recordBedLogout = function() end },
                    },
                    callClientFunction = function() return choice end,
                })
            local player =
            {
                changeState = function(_self, value) calls[#calls + 1] = { 'state', value } end,
                quitGame = function() calls[#calls + 1] = { 'quit' } end,
                logout = function() calls[#calls + 1] = { 'logout' } end,
                sendMessage = function() calls[#calls + 1] = { 'message' } end,
                endEvent = function() calls[#calls + 1] = { 'end' } end,
            }

            entity.onEventStarted(player, {}, 'talk')

            if choice == 1 or choice == 4 then
                assert(#calls == 1 and calls[1][1] == 'end', 'an unhandled choice only ends the bed event')
            else
                assert(#calls == 3 and calls[1][1] == 'state' and
                    calls[1][2] == bahamut.actorState.SITTING_ONOBJ,
                    'bed logout must preserve the sitting-object state before event teardown')
                assert(calls[2][1] == 'end', 'EndEvent must precede the bed terminal action')
                assert(calls[3][1] == (choice == 2 and 'quit' or 'logout'),
                    'the selected terminal action must follow EndEvent exactly once')
            end
        end
    end)

    it('does not carry supply eligibility into a later unaffiliated caller', function()
        local supplyMenus = 0
        local preJoinCalls = 0
        local entity = loadScript(
            'scripts/actor_templates/populace/PopulaceCompanySupply.lua',
            {
                bahamut =
                {
                    grandCompany = bahamut.grandCompany,
                    enpcClass = bahamut.enpcClass,
                    item = bahamut.item,
                },
                getStaticActor = function() return {} end,
                wait = function() end,
                callClientFunction = function(_player, name, ...)
                    if name == 'eventTalkPreJoin' then
                        preJoinCalls = preJoinCalls + 1
                    elseif name == 'delegateEvent' then
                        local args = { ... }
                        if args[3] == 'pENPCAskSupply' then
                            supplyMenus = supplyMenus + 1
                            return -1
                        end
                    end
                end,
            })
        local npc =
        {
            getActorClassId = function() return bahamut.enpcClass.STORM_LIEUTENANT_TAQA end,
        }
        local function makePlayer(company)
            return
            {
                gcCurrent = company,
                gcRankLimsa = 20,
                gcRankGridania = 20,
                gcRankUldah = 20,
                endEvent = function() end,
            }
        end

        entity.onEventStarted(makePlayer(bahamut.grandCompany.MAELSTROM), npc, 'talk')
        assert(supplyMenus == 1, 'the matching caller should enter the supply menu')
        entity.onEventStarted(makePlayer(0), npc, 'talk')
        assert(supplyMenus == 1 and preJoinCalls == 1,
            'the later unaffiliated caller should receive only the pre-join response')
    end)

    it('preserves MarketEntrance destinations and random ward rotation in native argument order', function()
        local cases =
        {
            {
                npc = 1090238,
                zone = bahamut.zone.LIMSA_LOMINSA_230,
                ward = 1093,
                start = 1261,
                exit = 1087,
                hq = 1512,
                wardZone = bahamut.zone.MARKET_WARDS,
                exitZone = bahamut.zone.LIMSA_LOMINSA_230,
                wardXYZ = { 160.000, 0.000, 135.000 },
                exitXYZ = { -420.000, 41.000, 435.000 },
                exitRot = -3.140,
                hqZone = bahamut.zone.MAELSTROM_COMMAND,
                hqXYZ = { 160.000, 0.000, -155.000 },
            },
            {
                npc = 1090264,
                zone = bahamut.zone.GRIDANIA_206,
                ward = 2099,
                start = 2261,
                exit = 2091,
                hq = 2526,
                wardZone = bahamut.zone.MARKET_WARDS_160,
                exitZone = bahamut.zone.GRIDANIA_206,
                wardXYZ = { 160.000, 0.000, 138.000 },
                exitXYZ = { -180.000, 22.000, -1408.000 },
                exitRot = 1.500,
                hqZone = bahamut.zone.ADDERS_NEST,
                hqXYZ = { 160.000, 0.000, -155.000 },
            },
            {
                npc = bahamut.enpcClass.MARKET_ENTRANCE,
                zone = bahamut.zone.ULDAH,
                ward = 3098,
                start = 3261,
                exit = 3091,
                hq = 3514,
                wardZone = bahamut.zone.MARKET_WARDS_180,
                exitZone = bahamut.zone.ULDAH,
                wardXYZ = { 160.000, 0.000, 185.000 },
                exitXYZ = { -210.000, 190.000, 25.000 },
                exitRot = 0.650,
                hqZone = bahamut.zone.HALL_OF_FLAMES,
                hqXYZ = { 160.000, 0.000, -155.000 },
            },
        }

        -- The ward exit classes are shared by the cities, so the ward zone
        -- the player stands in picks the city: Limsa class 1090239 in 134,
        -- class 1090266 in 160 (Gridania) and 180 (Ul'dah).
        for _, exit in ipairs(
            {
                { from = 1, npc = 1090239, zone = bahamut.zone.MARKET_WARDS },
                { from = 2, npc = 1090266, zone = bahamut.zone.MARKET_WARDS_160 },
                { from = 3, npc = 1090266, zone = bahamut.zone.MARKET_WARDS_180 },
            }) do
            local case = {}
            for key, value in pairs(cases[exit.from]) do case[key] = value end

            case.npc = exit.npc
            case.zone = exit.zone
            cases[#cases + 1] = case
        end

        local function runCase(case, selectedChoice)
            local zoneArgs = nil
            local menuCalls = 0
            local eventOrder = {}
            local randomBounds = nil
            local bahamutTable =
            {
                item = bahamut.item,
                zone = bahamut.zone,
                enpcClass = bahamut.enpcClass,
                spawn = bahamut.spawn,
                quest = bahamut.quest,
                questDispatch = { tryRouteEvent = function() return false end },
                gameMessage = bahamut.gameMessage,
                messageType = bahamut.messageType,
            }
            local entity = loadScript(
                'scripts/actor_templates/object/MarketEntrance.lua',
                {
                    bahamut = bahamutTable,
                    Quest = { getByQuestId = function() return nil end },
                    math =
                    {
                        pi = math.pi,
                        randomFloat = function(minimum, maximum)
                            randomBounds = { minimum, maximum }
                            eventOrder[#eventOrder + 1] = 'random'
                            return 0.75
                        end,
                    },
                    wait = function(seconds)
                        assert(seconds == 1)
                        eventOrder[#eventOrder + 1] = 'wait'
                    end,
                    getWorldMaster = function() return {} end,
                    getWorldManager = function()
                        return
                        {
                            changeZone = function(_manager, ...)
                                zoneArgs = { ... }
                                eventOrder[#eventOrder + 1] = 'zone'
                            end,
                        }
                    end,
                    callClientFunction = function(_player, name, ...)
                        if name == 'eventPushChoiceAreaOrQuest' then
                            menuCalls = menuCalls + 1
                            -- A choice the city's menu does not own loops the menu forever.
                            assert(menuCalls < 5, 'the market menu should accept the selected choice')
                            return selectedChoice
                        end

                        if name == 'eventPushStepPrvMarket' then return case.start end
                    end,
                })
            local player =
            {
                getPos = function() return { 0, 0, 0, case.zone } end,
                sendGameMessage = function() end,
                sendUserData = function() end,
                setCharVar = function() end,
                setLocalVar = function() end,
                endEvent = function() end,
            }
            entity.onEventStarted(player, { getActorClassId = function() return case.npc end }, 'talk')
            return zoneArgs, eventOrder, randomBounds, player
        end

        for _, case in ipairs(cases) do
            local args, order, bounds, player = runCase(case, case.ward)
            assert(args[1] == player and args[9] == case.wardZone and args[2] == nil and args[3] == 0 and
                args[4] == 0x02 and args[5] == case.wardXYZ[1] and args[6] == case.wardXYZ[2] and
                args[7] == case.wardXYZ[3] and args[8] == 0.75,
                'market ward entry should use its enum zone, authored XYZ, random rotation, and entrance spawn')
            assert(bounds[1] == -3.14 and bounds[2] == 3.14 and order[1] == 'random' and
                order[2] == 'wait' and order[3] == 'zone',
                'market ward entry should retain random range and draw-before-wait timing')

            args, order, bounds, player = runCase(case, case.hq)
            assert(args[1] == player and args[9] == case.hqZone and args[2] == nil and args[3] == 0 and
                args[4] == 0x02 and args[5] == case.hqXYZ[1] and args[6] == case.hqXYZ[2] and
                args[7] == case.hqXYZ[3] and args[8] == math.pi,
                'GC entrance should use its enum zone, authored XYZ, pi rotation, and entrance spawn')
            assert(bounds == nil and order[1] == 'wait' and order[2] == 'zone',
                'GC entrance should wait before transport without drawing a random rotation')

            args, order, bounds, player = runCase(case, case.exit)
            assert(args[1] == player and args[9] == case.exitZone and args[2] == nil and args[3] == 0 and
                args[4] == 0x02 and args[5] == case.exitXYZ[1] and args[6] == case.exitXYZ[2] and
                args[7] == case.exitXYZ[3] and args[8] == case.exitRot,
                'market exit should preserve enum zone, authored XYZ/rotation, and entrance spawn')
            assert(bounds == nil and order[1] == 'wait' and order[2] == 'zone',
                'market exit should wait before transport without drawing a random rotation')
        end
    end)

    -- Runs BazaarTradeCommand against a player fixture that models the native seam.
    local function runBazaarTrade(ready, saveResult, sellerParam)
        local state = { ended = 0, saves = 0 }
        local worldMaster = {}
        local itemRef = { actorId = 10, unknown = 0, itemPackage = 7, slot = 0 }
        local command = loadScript(
            'scripts/commands/client/BazaarTradeCommand.lua',
            {
                bahamut =
                {
                    eventActor = bahamut.eventActor,
                    inventoryLocation = { CURRENCY = 99 },
                    item = bahamut.item,
                    gameMessage = bahamut.gameMessage,
                    messageType = bahamut.messageType,
                },
                getWorldMaster = function() return worldMaster end,
            })
        local player =
        {
            getItemPackage = function(_self, requestedPackageId)
                state.packageId = requestedPackageId
                return
                {
                    getItemCount = function(_package, itemId)
                        state.gilItemId = itemId
                        return 500
                    end,
                }
            end,
            -- This fixture models the native preparation seam, which owns currency lookup.
            prepareBazaarPurchase = function(self, rewardItem, cost, seller, quantity, itemId)
                assert(rewardItem == itemRef and seller == 10 and quantity == 1 and itemId == 1,
                    'bazaar preparation must receive the unchanged item reference and quote identity')
                state.quotedTotal = cost
                state.availableGil = self:getItemPackage(99):getItemCount(bahamut.item.GIL)
                state.pending = state.availableGil >= cost
                return { pending = state.pending, applied = false }
            end,
            isBazaarPurchaseReady = function() return ready end,
            completeBazaarPurchase = function(_self, rewardItem, cost, seller, quantity, itemId)
                assert(ready, 'a held purchase must not be saved')
                assert(rewardItem == itemRef and cost == 400 and seller == 10 and quantity == 1 and itemId == 1,
                    'the save must repeat the validated quote unchanged')
                state.saves = state.saves + 1
                return saveResult
            end,
            sendGameMessage = function(self, recipient, sender, textId, messageType)
                assert(recipient == self and sender == worldMaster and messageType == bahamut.messageType.SYSTEM)
                state.messageId = textId
            end,
            endEvent = function() state.ended = state.ended + 1 end,
        }

        command.onEventStarted(
            player, {}, 'commandContent', itemRef, 400, 0, nil, sellerParam or 10, 1, 1, 0, nil, {})
        return state
    end

    it('passes the Gil quote to native bazaar preparation and saves it once', function()
        local state = runBazaarTrade(true, { pending = true, applied = true })

        assert(state.packageId == 99,
            'bazaar preparation fixture should read the currency package')
        assert(state.gilItemId == 1000001, 'bazaar preparation fixture should read the Gil item')
        assert(state.availableGil == 500 and state.quotedTotal == 400 and state.pending == true,
            '500 Gil should prepare the unchanged 400 Gil quote')
        assert(state.saves == 1, 'a pending quote must be saved exactly once')
        assert(state.messageId == nil and state.ended == 1,
            'a settled purchase must end its event once without a failure message')
    end)

    it('resolves an actor-typed seller parameter to its actor id', function()
        local state = runBazaarTrade(true, { pending = true, applied = true }, { actorId = 10 })
        assert(state.saves == 1 and state.ended == 1 and state.messageId == nil,
            'a seller named by an actor-typed parameter must reach native preparation as its id')
    end)

    it('reports a failed save and keeps a pending quote held while purchase is not ready', function()
        local failed = runBazaarTrade(true, { pending = true, applied = false, error = 'stale_quote' })
        assert(failed.saves == 1 and failed.messageId == bahamut.gameMessage.TRANSACTION_FAILED and failed.ended == 1,
            'a refused save must report the failure and end its event once')

        local held = runBazaarTrade(false, nil)
        assert(held.saves == 0 and held.messageId == bahamut.gameMessage.TRANSACTION_FAILED and held.ended == 1,
            'a pending quote must remain held and end its event once')
    end)

    describe('seller Bazaar commands', function()
        local function loadCommand(name, extra)
            local globals =
            {
                bahamut = { eventActor = bahamut.eventActor, gameMessage = bahamut.gameMessage, messageType = bahamut.messageType },
                getWorldMaster = function() return {} end,
            }
            for key, value in pairs(extra or {}) do globals[key] = value end

            return loadScript('scripts/commands/client/' .. name .. '.lua', globals)
        end

        local function makePlayer(overrides)
            local player = { ended = 0, messages = {} }
            player.sendGameMessage = function(self, _recipient, _sender, textId)
                self.messages[#self.messages + 1] = textId
            end
            player.endEvent = function(self) self.ended = self.ended + 1 end
            player.getID = function() return 10 end
            for key, value in pairs(overrides or {}) do player[key] = value end

            return player
        end

        it('lists an item through the native Deal binding and ends once', function()
            local itemRef = { actorId = 10, unknown = 0x71, itemPackage = 0, slot = 2 }
            local seen = nil
            local player = makePlayer(
                {
                    dealBazaarItem = function(_self, ref, mode, quantity, price)
                        seen = { ref = ref, mode = mode, quantity = quantity, price = price }
                        return { applied = true }
                    end,
                })
            loadCommand('BazaarDealCommand').onEventStarted(
                player, {}, 'commandForced', itemRef, 1000001, 12, nil, 10, 4, 25)
            assert(seen and seen.ref == itemRef and seen.mode == 12 and seen.quantity == 4 and seen.price == 25,
                'Deal must pass the item reference, mode, quantity and unit price unchanged')
            assert(#player.messages == 0 and player.ended == 1,
                'an applied Deal must end the event once without a failure message')
        end)

        it('reports a refused Deal and still ends the event', function()
            local itemRef = { actorId = 10, unknown = 0x71, itemPackage = 0, slot = 2 }
            local refused = makePlayer(
                {
                    dealBazaarItem = function() return { applied = false, error = 'bazaar_full' } end,
                })
            loadCommand('BazaarDealCommand').onEventStarted(
                refused, {}, 'commandForced', itemRef, 1000001, 12, nil, 10, 4, 25)
            assert(refused.messages[1] == bahamut.gameMessage.TRANSACTION_FAILED and refused.ended == 1,
                'a refused Deal must send TRANSACTION_FAILED and end the event once')

            local damaged = makePlayer(
                {
                    dealBazaarItem = function() return { applied = false, error = 'damaged' } end,
                })
            loadCommand('BazaarDealCommand').onEventStarted(
                damaged, {}, 'commandForced', itemRef, 1000001, 11, nil, 10, 1, 25)
            assert(damaged.messages[1] == bahamut.gameMessage.M25_ITEMS_LESS_THAN_MINT_CONDITION_25115 and damaged.ended == 1,
                'a damaged listing must send the mint condition row and end the event once')

            local calls = 0
            local malformed = makePlayer(
                {
                    dealBazaarItem = function()
                        calls = calls + 1
                        return { applied = true }
                    end,
                })
            loadCommand('BazaarDealCommand').onEventStarted(
                malformed, {}, 'commandForced', nil, 1000001, 12, nil, 10, 4, 25)
            assert(calls == 0 and malformed.messages[1] == bahamut.gameMessage.TRANSACTION_FAILED and malformed.ended == 1,
                'a Deal without an item reference must not reach the binding and must still end')
        end)

        it('withdraws a listing through the native Undeal binding', function()
            local itemRef = { actorId = 10, unknown = 0x71, itemPackage = 7, slot = 0 }
            local seen = nil
            local player = makePlayer(
                {
                    undealBazaarItem = function(_self, ref)
                        seen = ref
                        return { applied = true }
                    end,
                })
            loadCommand('BazaarUndealCommand').onEventStarted(
                player, {}, 'commandForced', itemRef, nil, 12, nil, 10)
            assert(seen == itemRef and #player.messages == 0 and player.ended == 1,
                'an applied Undeal must pass the listed item and end once')

            local refused = makePlayer(
                {
                    undealBazaarItem = function() return { applied = false, error = 'normal_full' } end,
                })
            loadCommand('BazaarUndealCommand').onEventStarted(
                refused, {}, 'commandForced', itemRef, nil, 12, nil, 10)
            assert(refused.messages[1] == bahamut.gameMessage.TRANSACTION_FAILED and refused.ended == 1,
                'a refused Undeal must send TRANSACTION_FAILED and end the event once')
        end)

        it('opens setup for the player and the inspect list only for an eligible player', function()
            local opened = {}
            local function check(targetId, inspectable)
                opened = {}
                local player = makePlayer(
                    {
                        isBazaarInspectTarget = function(_self, id) return id == targetId and inspectable end,
                    })
                local command = loadCommand('BazaarCheckCommand',
                    {
                        callClientFunction = function(_player, name) opened[#opened + 1] = name end,
                    })
                command.onEventStarted(player, {}, 'commandForced', nil, nil, nil, nil, targetId)
                assert(player.ended == 1, 'Check must end its event once')
            end

            check(10, false)
            assert(#opened == 1 and opened[1] == 'processSetupBazaar',
                'Check on the player must open the seller setup')
            check(20, true)
            assert(#opened == 1 and opened[1] == 'processChackBazaar',
                'Check on an eligible player must open the inspect list')
            check(30, false)
            assert(#opened == 0, 'Check on an ineligible target must open nothing')

            -- The client sends the target as an actor-typed parameter, decoded as { actorId = n }.
            local player = makePlayer(
                {
                    isBazaarInspectTarget = function(_self, id) return id == 20 end,
                })
            local command = loadCommand('BazaarCheckCommand',
                {
                    callClientFunction = function(_player, name) opened[#opened + 1] = name end,
                })
            opened = {}
            command.onEventStarted(player, {}, 'commandRequest', nil, nil, nil, nil, { actorId = 20 })
            assert(#opened == 1 and opened[1] == 'processChackBazaar',
                'an actor-typed Check target must open the inspect list')
        end)
    end)

    it('calls the lowerCamelCase inn-homepoint binding from a production inn NPC', function()
        local savedInn = nil
        local ended = false
        local entity = loadScript(
            'scripts/zones/Limsa_Lominsa/npcs/Mytesyn.lua',
            {
                bahamut =
                {
                    messageType = bahamut.messageType,
                    gameMessage = bahamut.gameMessage,
                    grandCompany = bahamut.grandCompany,
                    quest = { side = { THE_INK_THIEF = bahamut.quest.side.THE_INK_THIEF } },
                    questDispatch =
                    {
                        applySpawnGraphic = function() end,
                        tryRouteEvent = function() return false end,
                    },
                },
                getStaticActor = function() return {} end,
                callClientFunction = function() return 2 end,
                getWorldManager = function() return {} end,
                getWorldMaster = function() return {} end,
            })
        local player =
        {
            -- The Ink Thief is done, so Mytesyn reaches the inn desk menu
            -- rather than his gated normal line.
            hasCompletedQuest = function() return true end,
            getHomePointInn = function() return 0 end,
            setHomePointInn = function(_self, innId) savedInn = innId end,
            sendGameMessage = function() end,
            endEvent = function() ended = true end,
        }

        entity.onEventStarted(player, {})

        assert(savedInn == 1, 'Mytesyn should set the Limsa inn id')
        assert(ended == true, 'the inn interaction should end its event')
    end)

    -- The pure event predicate comes from the production shop globals.
    local productionShopHolder = {}
    loadScript('scripts/globals/shop.lua', { bahamut = productionShopHolder })
    local productionShop = productionShopHolder.shop

    local function runCompanyShop(rank)
        local mainMenuCalls = 0
        local shopAskCalls = 0
        local closed = false
        local purchaseCalls = {}
        local operations = {}
        local entity = loadScript(
            'scripts/actor_templates/populace/PopulaceCompanyShop.lua',
            {
                bahamut =
                {
                    messageType = bahamut.messageType,
                    gameMessage = bahamut.gameMessage,
                    grandCompany = bahamut.grandCompany,
                    enpcClass = bahamut.enpcClass,
                    item = bahamut.item,
                    inventoryLocation = { NORMAL = 1, KEYITEMS = 2 },
                    shop =
                    {
                        normalizeEventContext = productionShop.normalizeEventContext,
                        eventStockOpen = productionShop.eventStockOpen,
                        purchaseItem = function(_player, location, itemId, quantity, quality, cost, currencyItemId)
                            purchaseCalls[#purchaseCalls + 1] =
                            {
                                location, itemId, quantity, quality, cost, currencyItemId,
                            }
                            operations[#operations + 1] = { 'item', location, itemId, quantity, quality }
                            operations[#operations + 1] = { 'seal', currencyItemId, cost }
                        end,
                    },
                },
                callClientFunction = function(_player, name)
                    if name == 'eventTalkMainMenu' then
                        mainMenuCalls = mainMenuCalls + 1
                        return mainMenuCalls == 1 and 1 or -1
                    elseif name == 'eventShopMenuAsk' then
                        shopAskCalls = shopAskCalls + 1
                        return 0, shopAskCalls == 1 and 101022 or -1
                    elseif name == 'eventShopMenuClose' then
                        closed = true
                    end
                end,
                -- Mirrors gc_seal_shop_items.sql row 101022 (rank-11
                -- Limsa item, matching the assertions below).
                getGcSealShopItem = function(shopRowId)
                    if shopRowId == 101022 then
                        return
                        {
                            itemId = 8013201,
                            itemQuality = 1,
                            itemQuantity = 1,
                            sealCost = 1000,
                            rankRequirement = 11,
                            companyId = 1,
                            eventFlagRequirement = 0,
                            itemCategory = 2,
                        }
                    end

                    return nil
                end,
            })
        local player =
        {
            gcCurrent = 1,
            gcRankLimsa = rank,
            gcRankGridania = 0,
            gcRankUldah = 0,
            getSpecialEventWork = function() return 18 end,
            endEvent = function() end,
        }

        entity.onEventStarted(player, { getActorClassId = function() return 1500202 end }, 'talk')
        return purchaseCalls, operations, closed
    end

    it('rejects an under-rank production company-shop purchase without operations', function()
        local purchaseCalls, operations, closed = runCompanyShop(10)

        assert(#purchaseCalls == 0, 'rank 10 must not call company-shop purchaseItem for a rank-11 row')
        assert(#operations == 0, 'rank 10 must not mutate item or seal inventory')
        assert(closed, 'rank 10 must close the company shop after rejecting the row')
    end)

    it('buys the rank-11 production company-shop row at rank 11', function()
        local purchaseCalls, operations = runCompanyShop(11)

        assert(#purchaseCalls == 1, 'rank 11 should call company-shop purchaseItem once')
        assert(purchaseCalls[1][1] == 1 and purchaseCalls[1][2] == 8013201 and
            purchaseCalls[1][3] == 1 and purchaseCalls[1][4] == 1 and
            purchaseCalls[1][5] == 1000 and purchaseCalls[1][6] == bahamut.grandCompany.sealItem[bahamut.grandCompany.MAELSTROM],
            'rank 11 should request the rank-11 item for 1000 Limsa seals')
        assert(#operations == 2 and operations[1][1] == 'item' and
            operations[1][2] == 1 and operations[1][3] == 8013201 and
            operations[1][4] == 1 and operations[2][1] == 'seal' and
            operations[2][2] == bahamut.grandCompany.sealItem[bahamut.grandCompany.MAELSTROM] and operations[2][3] == 1000,
            'rank 11 should mutate the purchased item and Limsa seal balance')
    end)

    local function runProductionShopPurchase(purchaseResult, hasCurrency)
        local messages = {}
        local purchases = {}
        local bahamutTable =
        {
            enpcClass = bahamut.enpcClass,
            quest = bahamut.quest,
            item = bahamut.item,
            inventoryLocation = { NORMAL = 1, CURRENCY = 99 },
            invError = { SUCCESS = 0, FULL = 1, ALREADY_HAS_UNIQUE = 2, SYSTEM_ERROR = 3 },
            messageType = { SYSTEM = 1 },
            gameMessage = bahamut.gameMessage,
        }
        local entity = loadScript(
            'scripts/globals/shop.lua',
            {
                bahamut = bahamutTable,
                getWorldMaster = function() return {} end,
            })
        local currencyPackage =
        {
            hasItem = function() return hasCurrency ~= false end,
        }
        local itemPackage =
        {
            purchaseItem = function(_package, itemId, quantity, quality, currency, price)
                purchases[#purchases + 1] = { itemId, quantity, quality, currency, price }
                return purchaseResult
            end,
        }
        local player =
        {
            getItemPackage = function(_self, packageId)
                return packageId == bahamutTable.inventoryLocation.CURRENCY and currencyPackage or itemPackage
            end,
            sendGameMessage = function(_self, _player, _target, textId)
                messages[#messages + 1] = textId
            end,
            sendMessage = function() end,
        }
        bahamutTable.shop.purchaseItem(player, bahamutTable.inventoryLocation.NORMAL, 8013201, 1, 1, 1000, 1000201)
        return messages, purchases
    end

    local function isSealPurchase(purchases)
        return #purchases == 1 and purchases[1][1] == 8013201 and purchases[1][2] == 1 and
            purchases[1][3] == 1 and purchases[1][4] == 1000201 and purchases[1][5] == 1000
    end

    it('production shop settles payment and item through one purchase', function()
        local messages, purchases = runProductionShopPurchase(0)
        assert(isSealPurchase(purchases), 'production shop should request one seal purchase')
        assert(#messages == 1 and messages[1] == bahamut.gameMessage.EXCHANGE_SEALS,
            'a settled seal purchase should send the exchange message')
    end)

    it('production shop reports unique inventory rejection from the purchase', function()
        local messages, purchases = runProductionShopPurchase(2)
        assert(isSealPurchase(purchases), 'unique rejection should come from the single purchase request')
        assert(#messages == 1 and messages[1] == 40279,
            'unique production shop rejection should send the duplicate message')
    end)

    it('production shop reports full inventory from the purchase', function()
        local messages, purchases = runProductionShopPurchase(1)
        assert(isSealPurchase(purchases), 'full rejection should come from the single purchase request')
        assert(#messages == 1 and messages[1] == 60022,
            'full production shop rejection should send the full message')
    end)

    it('production shop refuses a short balance before the purchase', function()
        local messages, purchases = runProductionShopPurchase(0, false)
        assert(#purchases == 0, 'a short balance should not request a purchase')
        assert(#messages == 1 and messages[1] == bahamut.gameMessage.NOT_ENOUGH_GIL,
            'a short balance should send the not-enough message')
    end)

    it('normal stock preserves package aliases and mutable interaction views', function()
        local source =
        {
            [4001] = { [1064001] = { itemId = bahamut.item.WARPED_ARROW, itemQuality = 1, price = 2 } },
            [4002] = { [1064001] = { itemId = bahamut.item.WARPED_ARROW, itemQuality = 1, price = 2 } },
        }
        local loaded = { ['data/shops'] = source }
        local factory = loadScript('scripts/globals/shop.lua',
            { bahamut = {}, package = { loaded = loaded }, error = error, rawget = rawget })
        local held = factory.shopView(true)
        local row = held(1064001)
        assert(row.shopItemRowId == 1064001 and row.shopId == 4002 and row.price == 2)
        assert(source[4001][1064001].price == 2 and source[4002][1064001].price == 2)
        row.price = 17
        assert(held(1064001) == row and factory.shopView(true)(1064001).price == 2)
        loaded['data/shops'] = { [4001] = { [1064001] = { itemId = bahamut.item.WARPED_ARROW, itemQuality = '1', price = 25 } } }
        assert(not pcall(factory.shopView, true))
        assert(held(1064001).price == 17)
        loaded['data/shops'] = source
        assert(factory.shopView(true)(1064001).price == 2)
        loaded['data/shops'] = nil
        assert(not pcall(factory.shopView, true) and factory.shopView(false) == nil)
    end)

    local productionGcStock = loadScript('scripts/data/gc_seal_shop_items.lua', { bahamut = bahamut })
    local officerClass = { [1] = 1500202, [2] = 1500203, [3] = 1500201 }
    local eventRows = { [1] = { 102001, 102002 }, [2] = { 202001, 202002 }, [3] = { 302001, 302002 } }
    local normalRow = { [1] = 100001, [2] = 200001, [3] = 300001 }

    -- Runs the production CompanyShop template over production stock. The
    -- hook mutates the player or officer inside the client yield, so each
    -- case reads state that changed after the menu opened.
    local function runGcShop(options)
        local purchases = {}
        local closes = 0
        local asks = 0
        local menuCalls = 0
        local ranks = options.ranks or { 127, 127, 127 }
        local player =
        {
            gcCurrent = options.company,
            gcRankLimsa = ranks[1],
            gcRankGridania = ranks[2],
            gcRankUldah = ranks[3],
            context = options.context or 18,
            endEvent = function() end,
        }
        function player.getSpecialEventWork() return player.context end
        function player.getItemPackage(_self, location)
            assert(location == 2, 'the whistle is a key item')
            return
            {
                hasItem = function(_package, itemId)
                    return itemId == bahamut.item.CHOCOBO_WHISTLE and options.whistle == true
                end,
            }
        end

        local npc = { actorName = 'officer', classId = officerClass[options.company] }
        function npc.getActorClassId() return npc.classId end

        local entity = loadScript(
            'scripts/actor_templates/populace/PopulaceCompanyShop.lua',
            {
                bahamut =
                {
                    messageType = bahamut.messageType,
                    gameMessage = bahamut.gameMessage,
                    grandCompany = bahamut.grandCompany,
                    enpcClass = bahamut.enpcClass,
                    item = bahamut.item,
                    inventoryLocation = { NORMAL = 1, KEYITEMS = 2 },
                    shop =
                    {
                        normalizeEventContext = productionShop.normalizeEventContext,
                        eventStockOpen = productionShop.eventStockOpen,
                        purchaseItem = function(_player, _location, itemId, quantity, quality, cost, currencyItemId)
                            purchases[#purchases + 1] = { itemId, quantity, quality, cost, currencyItemId }
                        end,
                    },
                },
                callClientFunction = function(_player, name)
                    if name == 'eventTalkMainMenu' then
                        menuCalls = menuCalls + 1
                        return menuCalls <= #options.rows and 1 or -1
                    elseif name == 'eventShopMenuAsk' then
                        asks = asks + 1
                        if options.beforeReturn then
                            options.beforeReturn(player, npc)
                        end

                        return 0, options.rows[asks] or -1
                    elseif name == 'eventShopMenuClose' then
                        closes = closes + 1
                    end
                end,
                getGcSealShopItem = function(shopRowId) return productionGcStock[shopRowId] end,
            })
        entity.onEventStarted(player, npc, 'talk')
        return purchases, closes
    end

    it('admits issuance only without the whistle and bardings only with it', function()
        for company = 1, 3 do
            local issuanceRow = company * 100000 + 3001
            local bardingRows = { issuanceRow + 2, issuanceRow + 3, issuanceRow + 4 }
            for _, whistle in ipairs({ false, true }) do
                local issued = runGcShop({ company = company, rows = { issuanceRow }, whistle = whistle })
                assert(#issued == (whistle and 0 or 1), 'issuance with whistle=' .. tostring(whistle))

                for _, row in ipairs(bardingRows) do
                    local bought = runGcShop({ company = company, rows = { row }, whistle = whistle })
                    assert(#bought == (whistle and 1 or 0), row .. ' with whistle=' .. tostring(whistle))
                end
            end
        end
    end)

    it('normalizes the raw event work to 8 or 11 and admits rows by threshold', function()
        for _, raw in ipairs({ 0, 1, 7, 9, 10, 12, 18, 255 }) do
            assert(productionShop.normalizeEventContext(raw) == 0, 'raw ' .. raw .. ' must normalize to 0')
        end

        assert(productionShop.normalizeEventContext(nil) == 0 and productionShop.normalizeEventContext('8') == 0,
            'a missing or non-numeric raw work must normalize to 0')
        assert(productionShop.normalizeEventContext(8) == 8 and productionShop.normalizeEventContext(11) == 11,
            'raw 8 and 11 are the only retained contexts')

        assert(productionShop.eventStockOpen(0, 18) and productionShop.eventStockOpen(0, 0),
            'threshold-zero normal stock stays open at every context')
        assert(not productionShop.eventStockOpen(8, 18) and not productionShop.eventStockOpen(8, 0),
            'threshold 8 is closed at raw 18 and 0')
        assert(productionShop.eventStockOpen(0, 20) and not productionShop.eventStockOpen(8, 20)
            and not productionShop.eventStockOpen(11, 20), 'Calamity raw 20 opens no event stock')
        assert(productionShop.eventStockOpen(8, 8) and productionShop.eventStockOpen(8, 11),
            'threshold 8 passes at contexts 8 and 11')
        assert(not productionShop.eventStockOpen(11, 8) and not productionShop.eventStockOpen(11, 18),
            'threshold 11 is closed at context 8 and raw 18')
        assert(productionShop.eventStockOpen(11, 11), 'threshold 11 passes at context 11')

        for company = 1, 3 do
            assert(productionGcStock[eventRows[company][1]].eventFlagRequirement == 8 and
                productionGcStock[eventRows[company][2]].eventFlagRequirement == 11,
                'the retained event rows keep thresholds 8 and 11')
        end
    end)

    it('refuses every retained event row at the native raw 18 and still sells normal stock', function()
        for company = 1, 3 do
            local purchases, closes = runGcShop(
                {
                    company = company,
                    rows = { eventRows[company][1], eventRows[company][2], normalRow[company] },
                })
            assert(#purchases == 1 and purchases[1][1] == productionGcStock[normalRow[company]].itemId and
                purchases[1][5] == bahamut.grandCompany.sealItem[company],
                'only the threshold-zero control row buys at raw 18, with the company seal')
            assert(closes == 3, 'each refused event row and the final ask close the shop menu')
        end
    end)

    it('admits retained event rows only within the synthetic normalized context', function()
        for company = 1, 3 do
            local rows = { eventRows[company][1], eventRows[company][2] }
            local at8 = runGcShop({ company = company, context = 8, rows = rows })
            assert(#at8 == 1 and at8[1][1] == productionGcStock[rows[1]].itemId,
                'context 8 admits only the threshold-8 row')
            local at11 = runGcShop({ company = company, context = 11, rows = { rows[2], rows[1] } })
            assert(#at11 == 2, 'context 11 admits both retained rows')
            local at12 = runGcShop({ company = company, context = 12, rows = rows })
            assert(#at12 == 0, 'an unretained raw value admits neither retained row')
        end
    end)

    it('rereads company rank context and officer after every client yield', function()
        local function bought(options)
            local purchases = runGcShop(options)
            return #purchases
        end

        assert(bought(
                {
                    company = 1,
                    ranks = { 10, 0, 0 },
                    rows = { 101022 },
                    beforeReturn = function(player) player.gcRankLimsa = 11 end,
                }) == 1,
            'a rank earned while the menu was parked admits the row')
        assert(bought(
                {
                    company = 1,
                    ranks = { 11, 0, 0 },
                    rows = { 101022 },
                    beforeReturn = function(player) player.gcRankLimsa = 10 end,
                }) == 0,
            'a rank lost while the menu was parked refuses the row')
        assert(bought(
                {
                    company = 1,
                    rows = { 100001 },
                    beforeReturn = function(player) player.gcCurrent = 2 end,
                }) == 0,
            'a changed company refuses a row of the old company')
        assert(bought(
                {
                    company = 1,
                    rows = { 100001 },
                    beforeReturn = function(_, npc) npc.classId = officerClass[2] end,
                }) == 0,
            'a replaced officer of another company refuses the row')
        assert(bought(
                {
                    company = 1,
                    rows = { 100001 },
                    beforeReturn = function(_, npc) npc.classId = 1500293 end,
                }) == 0,
            'a replaced non-officer source refuses the row')
        assert(bought(
                {
                    company = 1,
                    rows = { 100001 },
                    beforeReturn = function(_, npc) npc.getActorClassId = function() return 0 end end,
                }) == 0,
            'a removed officer refuses the row')
        assert(bought(
                {
                    company = 1,
                    rows = { 102002 },
                    beforeReturn = function(player) player.context = 11 end,
                }) == 1,
            'a context read after the yield admits the threshold-11 row')
        assert(bought(
                {
                    company = 1,
                    context = 11,
                    rows = { 102002 },
                    beforeReturn = function(player) player.context = 18 end,
                }) == 0,
            'a context that returned to raw 18 refuses the threshold-11 row')
    end)
end)
