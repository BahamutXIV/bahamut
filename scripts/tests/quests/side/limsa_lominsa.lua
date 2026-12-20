-----------------------------------
-- Dispatch fixture: Limsa Lominsa
-----------------------------------

local loadDispatchScript = bahamut.test.dispatch.loadScript

local dispatchRows =
{
    {
        name = 'Private Eyes',
        questPath = 'scripts/quests/side/Private_Eyes.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Private Eyes
            -----------------------------------

            dofile('scripts/enum/quest.lua')
            dofile('scripts/enum/zone.lua')

            local PRIVATE_EYES = 110839

            describe('Quest dispatch', function()
                it('keeps the Mizzenmast bed offer marker in quest-owned data', function()
                    bahamut.questDispatch.reset()
                    local quest = loadDispatchScript(row)
                    local offer = bahamut.questDispatch.findOfferRoute(
                        {
                            getZoneId = function() return bahamut.zone.LIMSA_LOMINSA end,
                            hasQuest = function() return false end,
                            hasCompletedQuest = function(_self, id)
                                return id ~= bahamut.quest.side.PRIVATE_EYES
                            end,
                            getClassLevel = function() return 50 end,
                        }, 'Mizzenmast_Bed')
                    assert(offer and offer.entry.npc.onSpawnGraphic == 5,
                        'Mizzenmast bed must expose the offer marker through Quest')
                    assert(type(quest.canCompleteQuest) == 'function',
                        'Private Eyes must retain read-only objective polling')
                end)

                describe('The Mizzenmast stakeout beats', function()
                    -- A quest that transitions through the completion shorthand needs the
                    -- full owned-quest surface the transition helper reads.
                    local function makeOwnedQuest(prog)
                        local owned
                        owned =
                        {
                            _prog = prog,
                            getPhase = function() return owned._prog end,
                            saveData = function() end,
                            updateENpcs = function() end,
                            transition = function(_self, spec)
                                if owned._prog ~= spec.prog.from then
                                    return 'preconditionFailed'
                                end

                                owned._prog = spec.prog.to
                                return 'applied'
                            end,
                        }
                        return owned
                    end

                    local function makePlayer(prog, zoneId, eventResult)
                        local completed = {}
                        local owned = makeOwnedQuest(prog)
                        local player
                        player =
                        {
                            getZoneId = function() return zoneId end,
                            getCharVar = function(_self, name)
                                return name == string.format('Quest[%d]Prog', PRIVATE_EYES) and prog or 0
                            end,
                            hasQuest = function(_self, id) return id == PRIVATE_EYES and not completed[id] end,
                            getQuest = function(_self, id) return id == PRIVATE_EYES and owned or nil end,
                            getEventName = function() return nil end,
                            getEventResult = function() return eventResult end,
                            getEventType = function() return 1 end,
                            runEventFunction = function() return true end,
                            endEvent = function() end,
                            completeQuest = function(_self, id) completed[id] = true end,
                            _completed = completed,
                            _owned = owned,
                        }
                        return player
                    end

                    local function makeNpc(name)
                        return { actorName = name, setQuestGraphic = function() end }
                    end

                    before_each(function()
                        bahamut.questDispatch.reset()
                    end)

                    it('warps into the stakeout private area only when the join is accepted', function()
                        loadDispatchScript(row)

                        for _, case in ipairs({ { result = 1, expectWarp = true }, { result = 0, expectWarp = false } }) do
                            local warp
                            local realGetWorldManager = _G.getWorldManager
                            _G.getWorldManager = function()
                                return
                                {
                                    warpToPrivateArea = function(_self, _pl, area, index, x, y, z, rot)
                                        warp = { area = area, index = index, x = x, y = y, z = z, rot = rot }
                                    end,
                                }
                            end
                            local player = makePlayer(0, bahamut.zone.LIMSA_LOMINSA, case.result)
                            local npc = makeNpc('Private_Area_Entrance_Etc5l1')
                            -- A quest:progressEvent push always parks, so the live
                            -- completion is the coroutine resume, not the client's own
                            -- event finish.
                            bahamut.questDispatch.tryRouteCoroutineComplete(
                                player, npc, 'Private_Area_Entrance_Etc5l1', 'instanceAreaJoinAskInBasaClass')
                            _G.getWorldManager = realGetWorldManager

                            assert((warp ~= nil) == case.expectWarp,
                                'result ' .. tostring(case.result) .. ' should warp=' .. tostring(case.expectWarp))
                            if case.expectWarp then
                                assert(warp.area == 'PrivateAreaMasterPast' and warp.index == 5
                                    and warp.x == -220.948 and warp.y == 16.603
                                    and warp.z == -92.863 and warp.rot == -2.090,
                                    'the accepted join should warp to the declared stakeout spot')
                            end
                        end
                    end)

                    it('turns in at the Limsa cutscene push, paying the declared reward once', function()
                        loadDispatchScript(row)

                        local rewards = {}
                        local realGrant = bahamut.questReward and bahamut.questReward.grant
                        bahamut.questReward = bahamut.questReward or {}
                        bahamut.questReward.grant = function(_pl, reward) rewards[#rewards + 1] = reward end

                        local player = makePlayer(10, bahamut.zone.LIMSA_LOMINSA)
                        local npc = makeNpc('Cutscene_Push_Trigger_Etc5l1')
                        bahamut.questDispatch.tryRouteCoroutineComplete(
                            player, npc, 'Cutscene_Push_Trigger_Etc5l1', 'processEvent_020')

                        bahamut.questReward.grant = realGrant

                        assert(#rewards == 1 and rewards[1].exp == 500 and rewards[1].gil == nil
                            and rewards[1].seal_company == nil and rewards[1].seal_amount == nil,
                            'the cutscene push should pay its declared reward once')
                        assert(player._completed[PRIVATE_EYES] == true,
                            'the cutscene push should complete the quest')
                    end)
                end)
            end)
        end,
    },
}

for _, row in ipairs(dispatchRows) do
    describe(row.name, function()
        row.spec(row)
    end)
end
