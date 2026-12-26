-----------------------------------
-- Spec: Player Login Behavior
-----------------------------------

describe('starter login behavior', function()
    local capturedOnBeginLogin
    local capturedOnLogin

    setup(function()
        dofile('scripts/tests/helpers/msq_sandbox.lua')
        dofile('scripts/enum/aetheryte.lua')
        dofile('scripts/enum/class_name.lua')
        dofile('scripts/enum/equipment.lua')
        dofile('scripts/enum/inventory_location.lua')
        dofile('scripts/enum/initial_town.lua')
        dofile('scripts/enum/item.lua')
        dofile('scripts/enum/quest.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
        dofile('scripts/enum/journal_marker.lua')
        dofile('scripts/enum/tribe.lua')
        dofile('scripts/enum/zone.lua')
        dofile('scripts/data/starter_profiles.lua')
        for _, path in ipairs(
            {
                'scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua',
                'scripts/quests/main_scenario/Limsa_Lominsa/01_Shapeless_Melody.lua',
                'scripts/quests/main_scenario/Uldah/01_Flowers_for_All.lua',
            }) do
            bahamut.test.msq.loadFixtureScript(path)
        end

        dofile('scripts/globals/inn_dream.lua')
        dofile('scripts/globals/tutorial.lua')
        local playerObject = dofile('scripts/globals/player.lua')
        capturedOnBeginLogin = playerObject.onBeginLogin
        capturedOnLogin = playerObject.onLogin
    end)

    local function mkPlayer(cfg)
        local rec =
        {
            addQuest = {},
            homePoints = {},
            createDirector = nil,
            startDirector = nil,
            loginDirectorSet = false,
            kickEvent = nil,
            clearedQuestId = nil,
            clearQuestData = false,
            clearQuestFlags = false,
            batchItems = nil,
            itemBatches = {},
            singleItems = {},
            equipmentSets = {},
            itemRows = cfg.items or {},
            grants = {},
        }

        local questMock =
        {
            getPhase = function() return cfg.phase or 0 end,
            clearQuestData = function(self) rec.clearQuestData = true end,
            clearQuestFlags = function(self) rec.clearQuestFlags = true end,
        }

        local directorMock =
        {
            startDirector = function(self, immediate) rec.startDirector = immediate end,
        }

        local zoneMock =
        {
            createDirector = function(self, path, immediate)
                rec.createDirector = { path = path, immediate = immediate }
                return directorMock
            end,
        }

        local package =
        {
            capacity = 200,
            getItemAtSlot = function(_self, slot)
                assert(slot >= 0 and slot < 200, 'starter lookup must stay in package bounds')
                local item = rec.itemRows[slot + 1]
                if item ~= nil then
                    item.slot = slot
                end

                return item
            end,
            addItem = function(self, itemId)
                rec.singleItems[#rec.singleItems + 1] = itemId
                return self:addItems({ itemId })
            end,
            addItems = function(_self, items, quantities)
                if cfg.refuseArrows then
                    for _, itemId in ipairs(items) do
                        if itemId == bahamut.item.WARPED_ARROW then
                            return 1
                        end
                    end
                end

                if rec.batchItems == nil then
                    rec.batchItems = items
                end

                rec.itemBatches[#rec.itemBatches + 1] = items

                for index, itemId in ipairs(items) do
                    local quantity = quantities and quantities[index] or 1
                    rec.grants[#rec.grants + 1] = { itemId = itemId, quantity = quantity }
                    rec.itemRows[#rec.itemRows + 1] =
                    {
                        itemId = itemId,
                        quantity = quantity,
                        quality = 1,
                        id = 0,
                    }
                end

                return 0
            end,
        }

        local equipment =
        {
            getItemAtSlot = function(_self, slot)
                return cfg.equipment and cfg.equipment[slot] or nil
            end,
            set = function(_self, equipmentSlots, sourceSlots, sourcePackage)
                rec.equipmentSets[#rec.equipmentSets + 1] =
                {
                    equipmentSlots = equipmentSlots,
                    sourceSlots = sourceSlots,
                    sourcePackage = sourcePackage,
                }
            end,
        }

        local player =
        {
            charaWork =
            {
                parameterSave =
                {
                    state_mainSkill = { [0] = cfg.classId or 3 },
                },
            },
            playerWork =
            {
                guardian = cfg.guardian or 1,
                tribe = cfg.tribe or 1,
            },
            getID = function(self) return cfg.characterId or 0x100 end,
            getInitialTown = function(self) return cfg.initialTown end,
            getZoneId = function(self) return cfg.zoneId end,
            getPlaytime = function(self, _cached) return cfg.playTime end,
            getCharVar = function(_self, name)
                if string.match(name, '^Quest%[%d+%]Prog$') then return cfg.prog or 0 end

                if name == 'InnBedLogoutAt' then return 0 end

                assert(name == 'StarterArcherArrows', 'starter marker must use its exact key')
                return cfg.starterArrowsGranted and 1 or 0
            end,
            setCharVar = function(_self, name, value)
                assert(name == 'StarterArcherArrows' and value == 1, 'starter marker must record completion')
                cfg.starterArrowsGranted = true
            end,
            hasQuest = function(self, questId) return cfg.hasQuest[questId] == true end,
            hasCompletedQuest = function(self, questId) return cfg.completed[questId] == true end,
            addQuest = function(self, questId) rec.addQuest[#rec.addQuest + 1] = questId end,
            -- The host hands the hook a pre-hook snapshot, so a set in the
            -- same hook does not read back.
            getHomePoint = function(self) return cfg.homePoint or 0 end,
            setHomePoint = function(self, homepoint) rec.homePoints[#rec.homePoints + 1] = homepoint end,
            getZone = function(self) return zoneMock end,
            addDirector = function(self, _director) end,
            setLoginDirector = function(self, _director) rec.loginDirectorSet = true end,
            kickEvent = function(self, _director, eventName, immediate)
                rec.kickEvent = { eventName = eventName, immediate = immediate }
            end,
            getQuest = function(self, questId)
                rec.clearedQuestId = questId
                return questMock
            end,
            getItemPackage = function(_self, packageId)
                assert(packageId == 0, 'starter items must use the normal package')
                return package
            end,
            getEquipment = function() return equipment end,
        }

        return player, rec
    end

    local function runStarterLogin(classId, tribe, guardian)
        local player, rec = mkPlayer(
            {
                initialTown = 0,
                zoneId = 0,
                playTime = 0,
                hasQuest = {},
                completed = {},
                classId = classId,
                guardian = guardian or 1,
                tribe = tribe,
            })

        capturedOnBeginLogin(player)
        capturedOnLogin(player)
        return rec
    end

    it('preserves every class starter loadout in the authored data and one login', function()
        local cases =
        {
            { 2,  '4020001,8030701,8050728,8080601,8090307',         '0,10,12,14,15' },
            { 3,  '4030010,8031120,8050245,8080601,8090307',         '0,10,12,14,15' },
            { 4,  '4040001,8011001,8050621,8070346,8090307',         '0,8,12,13,15' },
            { 7,  '4070001,8030601,8050622,8080601,8090307,3920016', '0,10,12,14,15,5' },
            { 8,  '4080201,8030801,8051015,8080501,8090307',         '0,10,12,14,15' },
            { 22, '5020001,8030245,8050346,8080346,8090208',         '0,10,12,14,15' },
            { 23, '5030101,8030445,8050031,8080246,8090208',         '0,10,12,14,15' },
            { 29, '6010001,8050621,8070511,8080709,8090007',         '0,12,13,14,15' },
            { 30, '6020001,8050031,8070019,8080016,8090007',         '0,12,13,14,15' },
            { 31, '6030001,8031215,8050030,8080017,8090007',         '0,10,12,14,15' },
            { 32, '6040001,8030032,8050150,8080501,8090007',         '0,10,12,14,15' },
            { 33, '6050003,8010545,8030446,8080816,8090007',         '0,8,10,14,15' },
            { 34, '6060006,8030547,8050347,8080347,8090007',         '0,10,12,14,15' },
            { 35, '6070001,8010838,8030546,8050031,8090007',         '0,8,10,12,15' },
            { 36, '6080001,8010646,8031415,8080602,8090007',         '0,8,10,14,15' },
            { 39, '7010005,8050032,8070401,8080426,8090907',         '0,12,13,14,15' },
            { 40, '7020002,8012009,8031020,8050450,8090907',         '0,8,10,12,15' },
            { 41, '7030002,8012010,8050622,8080425,8090907',         '0,8,12,14,15' },
        }
        local sample
        for _, case in ipairs(cases) do
            local loadout = bahamut.starterProfile.classLoadouts[case[1]]
            assert(loadout ~= nil, 'class ' .. case[1] .. ' has no authored starter loadout')
            assert(table.concat(loadout.items, ',') == case[2],
                'class ' .. case[1] .. ' authored starter items changed')
            assert(table.concat(loadout.equipmentSlots, ',') == case[3],
                'class ' .. case[1] .. ' authored starter equipment changed')
            if case[1] == bahamut.classId.GLA then
                sample = case
            end
        end

        local rec = runStarterLogin(sample[1], 1)
        local classSet = rec.equipmentSets[1]
        assert(table.concat(rec.batchItems, ',') == sample[2],
            'class ' .. sample[1] .. ' starter items changed')
        assert(classSet.sourcePackage == 0 and
            table.concat(classSet.equipmentSlots, ',') == sample[3] and
            table.concat(classSet.sourceSlots, ',') == '0,1,2,3,4',
            'class ' .. sample[1] .. ' starter equipment changed')
    end)

    it('preserves every tribe starter loadout in the authored data and one login', function()
        local cases =
        {
            { 1,  8040001, 8060001 },
            { 2,  8040002, 8060002 },
            { 3,  8040003, 8060003 },
            { 4,  8040004, 8060004 },
            { 5,  8040006, 8060006 },
            { 6,  8040005, 8060005 },
            { 7,  8040007, 8060007 },
            { 8,  8040008, 8060008 },
            { 9,  8040010, 8060010 },
            { 10, 8040009, 8060009 },
            { 11, 8040011, 8060011 },
            { 12, 8040012, 8060012 },
            { 13, 8040013, 8060013 },
            { 14, 8040014, 8060014 },
            { 15, 8040015, 8060015 },
        }
        for _, case in ipairs(cases) do
            local loadout = bahamut.starterProfile.tribeLoadouts[case[1]]
            assert(loadout ~= nil and #loadout == 2 and loadout[1] == case[2] and loadout[2] == case[3],
                'tribe ' .. case[1] .. ' authored starter items changed')
        end

        local rec = runStarterLogin(3, 1)
        local raceSet = rec.equipmentSets[2]
        assert(#rec.itemBatches[2] == 2 and rec.itemBatches[2][1] == 8040001 and rec.itemBatches[2][2] == 8060001,
            'tribe 1 starter items changed')
        assert(raceSet.sourcePackage == 0 and
            table.concat(raceSet.equipmentSlots, ',') == '9,11' and
            table.concat(raceSet.sourceSlots, ',') == '5,6',
            'tribe 1 starter equipment changed')
    end)

    it('authors the ring for every guardian value and grants one on login', function()
        local cases =
        {
            9050081,
            9050075,
            9050080,
            9050078,
            9050072,
            9050079,
            9050070,
            9050071,
            9050073,
            9050077,
            9050076,
            9050074,
        }
        for guardian, ringId in ipairs(cases) do
            assert(bahamut.starterProfile.guardianLoadouts[guardian] == ringId,
                'guardian ' .. guardian .. ' authored starter ring changed')
        end

        local rec = runStarterLogin(3, 1, 1)
        local guardianSet = rec.equipmentSets[3]
        assert(#rec.singleItems == 1 and rec.singleItems[1] == cases[1],
            'guardian 1 starter ring changed')
        assert(guardianSet.sourcePackage == 0 and
            table.concat(guardianSet.equipmentSlots, ',') == '21' and
            table.concat(guardianSet.sourceSlots, ',') == '7',
            'guardian 1 starter ring equipment changed')
    end)

    it('grants Archer arrows from its class pack and offsets race and guardian gear', function()
        local rec = runStarterLogin(bahamut.classId.ARC, 1)
        assert(#rec.itemRows == 9, 'Archer must receive nine starter instances')
        assert(rec.itemRows[6].itemId == bahamut.item.WARPED_ARROW and rec.itemRows[6].quantity == 999,
            'Archer arrow stack must contain exactly 999 Warped Arrows')
        local pack = rec.equipmentSets[1]
        assert(pack.equipmentSlots[6] == 5 and pack.sourceSlots[6] == 5 and pack.sourcePackage == 0,
            'PACK destination 5 must link the projected arrow source slot')
        assert(table.concat(rec.equipmentSets[2].sourceSlots, ',') == '6,7', 'race gear must follow the class pack')
        assert(rec.equipmentSets[3].sourceSlots[1] == 8, 'guardian ring must follow race gear')
        for index = 1, 9 do
            if index ~= 6 then
                assert(rec.itemRows[index].quantity == 1, 'other starter grants must remain quantity one')
            end
        end
    end)

    it('preserves a saved Archer stack on a repeated zero-playtime login', function()
        local first = runStarterLogin(bahamut.classId.ARC, 1, 1)
        first.itemRows[6].quantity = 17
        local equipment = {}
        for index, slot in ipairs({ 0, 10, 12, 14, 15, 5, 9, 11, 21 }) do
            equipment[slot] = first.itemRows[index]
        end

        local player, rec = mkPlayer(
            {
                classId = bahamut.classId.ARC,
                playTime = 0,
                hasQuest = {},
                completed = {},
                items = first.itemRows,
                equipment = equipment,
                starterArrowsGranted = true,
            })
        capturedOnBeginLogin(player)
        assert(#rec.grants == 0 and #rec.equipmentSets == 0, 'saved gear must stay untouched')
        assert(#rec.itemRows == 9 and rec.itemRows[6].quantity == 17, 'remaining arrows must stay unchanged')
    end)

    it('does not refill depleted arrows when completed first login still has zero playtime', function()
        local equipment = {}
        for _, slot in ipairs({ 0, 10, 12, 14, 15, 9, 11, 21 }) do
            equipment[slot] = { id = 6000 + slot, quantity = 1, quality = 1 }
        end

        local player, rec = mkPlayer(
            {
                classId = bahamut.classId.ARC,
                playTime = 0,
                hasQuest = {},
                completed = {},
                equipment = equipment,
            })
        capturedOnBeginLogin(player)
        for _, grant in ipairs(rec.grants) do
            assert(grant.itemId ~= bahamut.item.WARPED_ARROW,
                'completed first-login equipment must guard against depleted-arrow refill')
        end

        assert(#rec.equipmentSets == 0, 'completed starter equipment must stay untouched')
    end)

    it('leaves refused starter arrows eligible for retry', function()
        local cfg =
        {
            classId = bahamut.classId.ARC,
            playTime = 0,
            hasQuest = {},
            completed = {},
            refuseArrows = true,
        }
        local player, rec = mkPlayer(cfg)
        capturedOnBeginLogin(player)
        assert(not cfg.starterArrowsGranted, 'failed projected arrow grant must not record completion')
        -- The native starter transaction rolls back all projected items on failure.
        cfg.refuseArrows = false
        player, rec = mkPlayer(cfg)
        capturedOnBeginLogin(player)
        assert(cfg.starterArrowsGranted, 'successful arrow retry must record completion')
        assert(rec.itemRows[6].itemId == bahamut.item.WARPED_ARROW and rec.itemRows[6].quantity == 999,
            'retry must add exactly one complete starter stack')
    end)

    it('does not refill depleted arrows after another starter slot is unequipped', function()
        local player, rec = mkPlayer(
            {
                classId = bahamut.classId.ARC,
                playTime = 0,
                hasQuest = {},
                completed = {},
                starterArrowsGranted = true,
            })
        capturedOnBeginLogin(player)
        for _, grant in ipairs(rec.grants) do
            assert(grant.itemId ~= bahamut.item.WARPED_ARROW,
                'saved starter completion must survive unrelated equipment changes')
        end
    end)

    it('does not replace a player-selected PACK item', function()
        local player, rec = mkPlayer(
            {
                classId = bahamut.classId.ARC,
                playTime = 0,
                hasQuest = {},
                completed = {},
                equipment = { [5] = { itemId = 3920001, quantity = 5, quality = 1, id = 5002 } },
            })
        capturedOnBeginLogin(player)
        assert(#rec.itemRows == 8, 'selected PACK gear must not trigger a replacement starter grant')
        assert(#rec.equipmentSets == 3, 'selected PACK link must remain untouched')
    end)

    it('Gridania fresh login adds the starter quest and starts the opening director', function()
        local player, rec = mkPlayer(
            {
                initialTown = 2,
                zoneId = 166,
                playTime = 0,
                hasQuest = {},
                completed = {},
            })

        capturedOnBeginLogin(player)

        assert(#rec.addQuest == 1 and rec.addQuest[1] == 110005,
            'Gridania login should addQuest(110005)')
        assert(#rec.homePoints == 1 and rec.homePoints[1] == bahamut.aetheryte.GRIDANIA,
            'Gridania login should setHomePoint(1280061)')
        assert(rec.createDirector ~= nil and rec.createDirector.path == 'OpeningDirector',
            'Gridania login should createDirector(OpeningDirector)')
        assert(rec.startDirector == false,
            'Gridania login should startDirector(false)')
        assert(rec.loginDirectorSet == true, 'Gridania login should setLoginDirector')
        assert(rec.kickEvent ~= nil and rec.kickEvent.eventName == 'noticeEvent',
            'Gridania login should kickEvent noticeEvent')
        assert(player.positionX == 369.543, 'Gridania login should set positionX')
        assert(player.positionY == 4.210, 'Gridania login should set positionY')
        assert(player.positionZ == -706.107, 'Gridania login should set positionZ')
        assert(player.rotation == -1.267, 'Gridania login should set rotation')
        assert(rec.clearedQuestId == 110005, 'Gridania login should getQuest(110005)')
        assert(rec.clearQuestData == true, 'Gridania login should clearQuestData')
        assert(rec.clearQuestFlags == true, 'Gridania login should clearQuestFlags')
    end)

    it('tutorial reset clears stale flag and counter CharVars on relog', function()
        local player, rec = mkPlayer(
            {
                initialTown = 1,
                zoneId = 193,
                playTime = 100,
                hasQuest = { [110001] = true },
                completed = {},
            })

        -- Seed every declared flag var plus the counter slots as stale 1s
        -- a reset routed through the native handle alone leaves them behind.
        local definition = Quest.getByQuestId(110001)
        local vars = {}
        for name in pairs(definition.flags) do
            vars[definition.varPrefix .. name] = 1
        end

        for index = 0, 3 do
            vars[definition.varPrefix .. 'Counter' .. index] = 1
        end

        rec.questVars = vars
        local questMock = player:getQuest(110001)
        questMock.getQuestFlag = function(_self, _bit) return false end
        questMock.getCharVar = function(_self, name) return vars[name] or 0 end
        questMock.setCharVar = function(_self, name, value) vars[name] = value end

        capturedOnBeginLogin(player)

        for name, value in pairs(vars) do
            assert(value == 0,
                'relog reset must zero ' .. name .. ', found ' .. tostring(value))
        end
    end)

    it('preserves later opener progress on a return to the starting zone', function()
        local player, rec = mkPlayer(
            {
                initialTown = 0,
                zoneId = 166,
                playTime = 100,
                hasQuest = { [110005] = true },
                phase = 10,
                prog = 10,
            })
        capturedOnBeginLogin(player)
        assert(not rec.clearQuestData and rec.createDirector == nil,
            'later story progress must not restart the opener')
    end)

    it('Uldah fresh login adds the starter quest and starts the opening director immediately', function()
        local player, rec = mkPlayer(
            {
                initialTown = 3,
                zoneId = 184,
                playTime = 0,
                hasQuest = {},
                completed = {},
            })

        capturedOnBeginLogin(player)

        assert(#rec.addQuest == 1 and rec.addQuest[1] == 110009,
            'Uldah login should addQuest(110009)')
        assert(#rec.homePoints == 1 and rec.homePoints[1] == bahamut.aetheryte.ULDAH,
            'Uldah login should setHomePoint(1280031)')
        assert(rec.createDirector ~= nil and rec.createDirector.path == 'OpeningDirector',
            'Uldah login should createDirector(OpeningDirector)')
        assert(rec.startDirector == true,
            'Uldah login should startDirector(true)')
        assert(rec.loginDirectorSet == true, 'Uldah login should setLoginDirector')
        assert(rec.kickEvent ~= nil and rec.kickEvent.eventName == 'noticeEvent',
            'Uldah login should kickEvent noticeEvent')
        assert(player.positionX == 5.364, 'Uldah login should set positionX')
        assert(player.positionY == 196.000, 'Uldah login should set positionY')
        assert(player.positionZ == 133.656, 'Uldah login should set positionZ')
        assert(player.rotation == -2.849, 'Uldah login should set rotation')
    end)

    it('Uldah repairs a missing starter quest after an interrupted smoke login', function()
        local player, rec = mkPlayer(
            {
                initialTown = 3,
                zoneId = 184,
                playTime = 1,
                hasQuest = {},
                completed = {},
            })

        capturedOnBeginLogin(player)

        assert(#rec.addQuest == 1 and rec.addQuest[1] == 110009,
            'Uldah repair should still addQuest(110009)')
        assert(rec.createDirector ~= nil and rec.createDirector.path == 'OpeningDirector',
            'Uldah repair should create the opening director')
        assert(rec.loginDirectorSet == true, 'Uldah repair should setLoginDirector')
        assert(rec.kickEvent ~= nil and rec.kickEvent.eventName == 'noticeEvent',
            'Uldah repair should kickEvent noticeEvent')
    end)

    it('recovers an opener from its held quest and current zone', function()
        local player, rec = mkPlayer(
            {
                initialTown = 2,
                zoneId = 193,
                playTime = 1,
                hasQuest = { [110001] = true },
                completed = {},
            })

        capturedOnBeginLogin(player)

        assert(#rec.addQuest == 0,
            'a different starting town must not add its quest outside its zone')
        assert(rec.createDirector ~= nil and rec.startDirector == true,
            'the held Limsa opener must recover in the Limsa opening zone')
        assert(rec.clearedQuestId == 110001,
            'the recovered director must clear the held opener quest')
    end)

    it('Uldah skips a completed starter quest and never re-fires the opening director', function()
        local player, rec = mkPlayer(
            {
                initialTown = 3,
                zoneId = 184,
                playTime = 1,
                hasQuest = {},
                completed = { [110009] = true },
            })

        capturedOnBeginLogin(player)

        assert(#rec.addQuest == 0,
            'completed opener must not be re-added as active')
        assert(rec.createDirector == nil,
            'completed opener must not re-fire the opening director')
    end)

    it('defaults a missing home point to the home city aetheryte on any login', function()
        local player, rec = mkPlayer(
            {
                initialTown = 1,
                zoneId = 133,
                playTime = 900,
                hasQuest = {},
                completed = { [110001] = true, [110002] = true },
            })

        capturedOnBeginLogin(player)

        assert(#rec.homePoints == 1 and rec.homePoints[1] == bahamut.aetheryte.LIMSA_LOMINSA,
            'a returning Limsa character with no home point should get the Limsa aetheryte')
    end)

    it('keeps a home point the player already set', function()
        local player, rec = mkPlayer(
            {
                initialTown = 1,
                zoneId = 133,
                playTime = 900,
                homePoint = bahamut.aetheryte.CAMP_BEARDED_ROCK,
                hasQuest = {},
                completed = { [110001] = true, [110002] = true },
            })

        capturedOnBeginLogin(player)

        assert(#rec.homePoints == 0, 'a set home point must not be overwritten at login')
    end)

    it('keeps a saved home point while recovering a missing opener', function()
        local player, rec = mkPlayer(
            {
                initialTown = 3,
                zoneId = 184,
                playTime = 1,
                homePoint = bahamut.aetheryte.CAMP_BEARDED_ROCK,
                hasQuest = {},
                completed = {},
            })

        capturedOnBeginLogin(player)

        assert(#rec.addQuest == 1 and rec.addQuest[1] == 110009,
            'the missing opener should still be recovered')
        assert(#rec.homePoints == 0,
            'opener recovery must not replace a saved home point')
    end)

    it('clears the logging-in character completion records', function()
        local player = mkPlayer(
            {
                initialTown = 3,
                zoneId = 184,
                playTime = 1,
                hasQuest = {},
                completed = { [110009] = true },
                characterId = 0x331,
            })
        local other = { getID = function() return 0x332 end }
        local activeQuest = { transition = function() return 'applied' end }

        bahamut.quest.armCompletion(player, activeQuest, 'coroutineComplete')
        bahamut.quest.armCompletion(other, activeQuest, 'coroutineComplete')

        capturedOnBeginLogin(player)

        assert(bahamut.quest.takeCompletion(player) == nil,
            'a new session must start with no completion record of its own')
        assert(bahamut.quest.takeCompletion(other) ~= nil,
            'another character must keep its completion record')
    end)
end)
