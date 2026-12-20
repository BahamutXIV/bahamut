-----------------------------------
-- Dispatch fixture: Uldah
-----------------------------------

local loadDispatchScript = bahamut.test.dispatch.loadScript

local dispatchRows =
{
    {
        name = 'The Usual Suspect',
        questPath = 'scripts/quests/side/The_Usual_Suspect.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: The Usual Suspect
            -----------------------------------

            dofile('scripts/enum/quest.lua')
            dofile('scripts/enum/zone.lua')

            describe('Interaction sections', function()
                local quest

                setup(function()
                    quest = Quest.getByQuestId(
                            bahamut.quest.side.THE_USUAL_SUSPECT)
                        or loadDispatchScript(row)
                end)

                it('keeps the Hourglass Bed offer marker in Quest ownership', function()
                    local found = false
                    for _, offer in ipairs(quest.offers) do
                        local npcs = offer[bahamut.zone.ULDAH]
                        if npcs and npcs.Hourglass_Bed then
                            found = true
                            assert(npcs.Hourglass_Bed.onSpawnGraphic == 5,
                                'Hourglass Bed should retain the 5 marker')
                        end
                    end

                    assert(found, 'Hourglass Bed should be registered as an offer route')
                end)

                it('forwards the keyed completion transition result and pays the declared reward', function()
                    local owned =
                    {
                        transition = function(_self, spec)
                            assert(spec.milestone == 'completion:event')
                            assert(spec.prog.from == 1 and spec.prog.to == 2)
                            assert(spec.journal.phase == 2)
                            assert(spec.cause == 'coroutineComplete')
                            return 'applied'
                        end,
                    }
                    local player =
                    {
                        getQuest = function(_self, id)
                            assert(id == bahamut.quest.side.THE_USUAL_SUSPECT)
                            return owned
                        end,
                    }

                    -- completion:event carries a declared reward, so
                    -- Quest:transition reaches bahamut.questReward.grant.
                    -- Record it rather than routing through the real
                    -- quest reward grant, which needs a full player double.
                    local declaredReward = quest.rewards['completion:event']
                    local savedQuestReward = bahamut.questReward
                    local grants = {}
                    bahamut.questReward =
                    {
                        grant = function(grantedPlayer, reward)
                            grants[#grants + 1] = { player = grantedPlayer, reward = reward }
                        end,
                    }

                    local result = quest:transition(player,
                        {
                            milestone = 'completion:event',
                            prog = { from = 1, to = 2 },
                            journal = { phase = 2 },
                            cause = 'coroutineComplete',
                        })

                    bahamut.questReward = savedQuestReward

                    assert(result == 'applied', 'completion transition should be applied')
                    assert(#grants == 1,
                        'the completion:event transition should pay the declared reward exactly once, paid '
                        .. tostring(#grants) .. ' times')
                    assert(grants[1].player == player,
                        'the reward should be granted to the transitioning player')
                    assert(grants[1].reward.exp == declaredReward.exp and
                        grants[1].reward.gil == declaredReward.gil and
                        grants[1].reward.seal_company == declaredReward.seal_company and
                        grants[1].reward.seal_amount == declaredReward.seal_amount,
                        'the granted reward should match the quest-declared completion:event reward')
                end)

                it('warps into the investigation from the SEQ_000 private-area entrance', function()
                    bahamut.questDispatch.reset()
                    loadDispatchScript(row)

                    for _, zoneId in ipairs({ bahamut.zone.ULDAH, bahamut.zone.ULDAH_209 }) do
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

                        local player =
                        {
                            getZoneId = function() return zoneId end,
                            getCharVar = function(_self, name)
                                return name == string.format('Quest[%d]Prog', bahamut.quest.side.THE_USUAL_SUSPECT) and 0 or 0
                            end,
                            hasQuest = function(_self, id) return id == bahamut.quest.side.THE_USUAL_SUSPECT end,
                            getQuest = function(_self, id) return id == bahamut.quest.side.THE_USUAL_SUSPECT and {} or nil end,
                            getEventName = function() return nil end,
                            getEventResult = function() return nil end,
                            getEventType = function() return 1 end,
                            runEventFunction = function() return true end,
                            endEvent = function() end,
                        }
                        local npc = { actorName = 'Private_Area_Entrance_Etc5u1', setQuestGraphic = function() end }
                        local routed = bahamut.questDispatch.tryRouteEvent(player, npc, 'Private_Area_Entrance_Etc5u1')
                        _G.getWorldManager = realGetWorldManager

                        assert(routed == true, 'the entrance should route at SEQ_000 in zone ' .. zoneId)
                        assert(warp and warp.area == 'PrivateAreaMasterPast' and warp.index == 11
                            and warp.x == -206.712 and warp.y == 195.148
                            and warp.z == 151.064 and warp.rot == 1.821,
                            'the entrance should warp to PrivateAreaMasterPast 11 at -206.712,195.148,151.064,1.821')
                    end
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
