-----------------------------------
-- Spec: Limsa Lominsa
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

local loadFixtureScript = bahamut.test.msq.loadFixtureScript

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/aetheryte.lua')
dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/equipment.lua')
dofile('scripts/enum/initial_town.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/quest.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/tribe.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/data/starter_profiles.lua')
dofile('scripts/data/duty_trails.lua')
local starterProfile = bahamut.starterProfile

describe('Limsa MSQ chain walkthrough', function()
    local limsaHobMasterPastActorId = 0xA0FC0002
    local limsaBaderonActorId = 0xA0FC0012
    local npcLsCommandActorId = 0xA0F05E95
    local OP_GAME_MESSAGE_DISPID = 0x0161
    local OP_GAME_MESSAGE_WITHOUT_ACTOR = 0x0166
    local SHAPELESS_MELODY = bahamut.quest.mainScenario.SHAPELESS_MELODY
    local MAN0L1 = bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN
    local LEGENDS_ADRIFT = bahamut.quest.mainScenario.LEGENDS_ADRIFT

    local function actorId(zoneId, uniqueId)
        return assert(bahamut.test.findActorId(zoneId, uniqueId),
            'missing production actor: ' .. uniqueId)
    end

    local function npcActorId(zoneId, actorNumber)
        return 1073741824 + (zoneId * 524288) + actorNumber
    end
    local function contentNpcActorId(zoneId, battleNpcId)
        return npcActorId(zoneId, 0x40000 + (battleNpcId % 1000))
    end

    it('drives the full Shapeless Melody runthrough: opener -> Man0l1', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 193,
                mainSkill = 3,
                quests = { { id = SHAPELESS_MELODY, phase = 5 } },
            })
        p.player:seedCharVar('Quest[110001]Prog', 5)
        local directorId = p:seedDirector('Quest/QuestDirectorMan0l001')
        p:seedContentArea(directorId)

        local mob1, mob2, mob3 = contentNpcActorId(193, 193000), contentNpcActorId(193, 193001), contentNpcActorId(193, 193002)
        local position = starterProfile.towns[starterProfile.townByZone[193]].position
        for _, mob in ipairs({ mob1, mob2, mob3 }) do
            p:registerMob(
                {
                    actorId = mob,
                    classId = 2205403,
                    zoneId = 193,
                    allegiance = 0,
                    homeX = position.x,
                    homeY = position.y,
                    homeZ = position.z,
                    roamRadius = 0.0,
                    hp = 100,
                    hpMax = 100,
                })
        end

        for _, ally in ipairs({ contentNpcActorId(193, 193003), contentNpcActorId(193, 193004) }) do
            p:registerMob(
                {
                    actorId = ally,
                    classId = 2290002,
                    zoneId = 193,
                    homeX = 0.000,
                    homeY = 0.000,
                    homeZ = 0.000,
                    roamRadius = 0.0,
                    hp = 600,
                    hpMax = 600,
                })
        end

        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded()
        p.player:updateEvent(directorId, 5)
        p:assertWaitSignal('playerActive')

        p:driveSignal('playerActive')
        p:advanceTime(1.0)
        p:trigger(directorId, 'noticeEvent', 5)
        p.player:updateEvent(directorId, 5)
        p:assertWaitSignal('playerAttack')

        p:engage(mob1):advanceActionTick(5000)
        p:assertWaitSignal('tpOver1000')
        p:addTp(1000)
        p:assertWaitSignal('weaponskillUsed')

        p:driveSignal('weaponskillUsed')
        p:assertWaitSignal('battleComplete')
        p:damageMob(mob1, 100)
        p:assertWaitSignal('battleComplete')
        p:damageMob(mob2, 100)
        p:assertWaitSignal('battleComplete')
        p:damageMob(mob3, 100)

        p:advanceTime(3.0)
        p:advanceTime(2.0)
        p:trigger(directorId, 'noticeEvent', 5)
        p.player:updateEvent(directorId, 5)
        p:assertPhase(SHAPELESS_MELODY, 10)

        p:assertHasQuest(SHAPELESS_MELODY):assertNoQuest(MAN0L1)

        p:trigger(limsaHobMasterPastActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent020_9')
        p:assertHasQuest(SHAPELESS_MELODY):assertNoQuest(MAN0L1)

        p:advanceEvent(1)
            :expectSucceeded()
            :expectDelegatedEvent('processEvent010')
        p:assertHasQuest(MAN0L1):assertNoQuest(SHAPELESS_MELODY)
        p:assertZone(230):assertPrivateAreaType(1)

        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(SHAPELESS_MELODY):assertHasQuest(MAN0L1):assertPhase(MAN0L1, 0)
        p:assertZone(133):assertPrivateAreaType(2)

        p:trigger(limsaBaderonActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent020')
        p:assertPhase(MAN0L1, 0)

        p:advanceEvent():expectSucceeded()
        p:expectOpcode(0x012F)
        for index = 1, #p.last.clientSends do
            local packet = p.last.clientSends[index]
            if packet.opcode == 0x012F then
                assert(packet.payload[0x31] == 0x03,
                    'the tutorial Notice Kick must stage its owner until the director is ready')
            end
        end

        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 3)
        p:assertZone(133)
        p.player:seedCharVar('Quest[110002]Prog', 3)

        p:trigger(npcLsCommandActorId, 'commandContent', 'command', 0)
            :expectSucceeded()
            :expectOpcode(OP_GAME_MESSAGE_DISPID)
            :expectEnd()
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 3)

        assert(p.player:gotoZone(128))
        p:assertZone(128):assertPrivateAreaType(0)
        -- This submits the push packet handler after the walkthrough seeds visibility.
        p:trigger(actorId(128, 'Camp_Beardedrock_Aetheryte'), 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent025')
        p:assertPhase(MAN0L1, 3)
        p.last = p.player:updateEvent(nil, 2)
        p:expectSucceeded()
        -- The transition applies as the touch flow completes, after the
        -- aetheryte menu park resolves.
        p.last = p.player:updateEvent(nil, 2)
        p:expectSucceeded():expectEnd()
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 5)
        assert(p.player:getCharVar('Quest[110002]Prog') == 5,
            'the attunement must advance prog with the journal phase')
    end)

    it('creates the after-warp director before routing its Limsa notice', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 133,
                quests = { { id = MAN0L1, phase = 0 } },
            })

        p:trigger(limsaBaderonActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded()
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 3):assertZone(133)

        local directorId = p:findDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0,
            'the Baderon arrival must create its after-warp director')
        for index = 1, #p.last.clientSends do
            local packet = p.last.clientSends[index]
            assert(not (packet.opcode == 0x00CA and packet.sourceId == directorId),
                'the notice director must first project in the arrival bundle')
        end

        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded()
            :expectDelegatedEvent('processEventTu_001')
        p:advanceEvent():expectSucceeded():expectEnd()
    end)

    it('routes the AfterQuestWarpDirector noticeEvent to onNotice at SEQ_003', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 133,
                quests = { { id = MAN0L1, phase = 3 } },
            })
        p.player:seedCharVar('Quest[110002]Prog', 3)
        local directorId = p:seedDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        for index = 1, #p.last.clientSends do
            assert(p.last.clientSends[index].opcode ~= 0x0131,
                'clearing the Notice target must not end its event')
        end

        p:advanceEvent()
            :expectSucceeded()
            :expectDelegatedEvent('processEventTu_001')
        for index = 1, #p.last.clientSends do
            local packet = p.last.clientSends[index]
            assert(packet.opcode ~= 0x0131,
                'the tutorial must retain its Notice event until the client continuation')
        end

        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 3)
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 3)
    end)

    it('drives Man0l1 SEQ_005-007: Baderon recommendation + guild errands', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 133,
                quests = { { id = MAN0L1, phase = 5 } },
            })
        p.player:seedCharVar('Quest[110002]Prog', 5)
        local publicBaderonActorId = actorId(133, 'Baderon')
        local charlysActorId = actorId(230, 'Charlys')
        local isaudorelActorId = actorId(230, 'Isaudorel')
        local mskTriggerActorId = actorId(230, 'Msk_Trigger')

        p:trigger(publicBaderonActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent026')
        p:assertPhase(MAN0L1, 5)
        p:advanceEvent():expectSucceeded()
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 6)

        p:trigger(publicBaderonActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent027')
        p:assertPhase(MAN0L1, 6)
        p:advanceEvent():expectSucceeded()
            :expectQuestGraphic(publicBaderonActorId, 0x0)
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 7)

        p:trigger(publicBaderonActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent027_2')
        p:advanceEvent():expectSucceeded()
        p.player:seedCharVar('Quest[110002]Prog', 7)

        assert(p.player:gotoZone(230))
        p:trigger(charlysActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded():expectNoDelegatedEvent('processEvent033')
            :expectQuestGraphic(charlysActorId, 0x0)
        p:trigger(charlysActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent030_2')
        p:advanceEvent():expectSucceeded()

        p:trigger(isaudorelActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent035')
        p:advanceEvent():expectSucceeded()
            :expectQuestGraphic(isaudorelActorId, 0x0)
        p:assertCounter(MAN0L1, 1, 1)
        p:trigger(isaudorelActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent035_2')
        p:advanceEvent():expectSucceeded()
        p:assertCounter(MAN0L1, 0, 1)

        assert(p.player:gotoZone(133))
        p:trigger(publicBaderonActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent027_3')
        p:advanceEvent():expectSucceeded()
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 7)

        assert(p.player:gotoZone(230))
        p:trigger(mskTriggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent040')
        p:advanceEvent():expectSucceeded()
        p:assertCounter(MAN0L1, 1, 2)
        p:assertZone(230)
    end)

    it('drives Man0l1 MSK Echo: Isaudorel sends the player deeper (MSK 2 -> 3)', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 230,
                quests = { { id = MAN0L1, phase = 7, counters = { 0, 2 } } },
            })
        p.player:seedCharVar('Quest[110002]Prog', 7)
        p:trigger(actorId(230, 'Isaudorel'), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent050')
        p:advanceEvent():expectSucceeded()
        p:assertCounter(MAN0L1, 1, 3)
        p:assertPrivateAreaType(3)
    end)

    it('drives Man0l1 Echo exit (MSK 3 -> 4) without completion when CUL is unfinished', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 230,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 3,
                quests = { { id = MAN0L1, phase = 7, counters = { 0, 3 } } },
            })
        p.player:seedCharVar('Quest[110002]Prog', 7)
        p:trigger(actorId(230, 'Echo_Exit_Trigger'), 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent060')
        p:advanceEvent():expectSucceeded():expectNoDelegatedEvent('processEvent033')
        p:assertCounter(MAN0L1, 1, 4)
        p:assertPrivateAreaType(0)
    end)

    it('completes Man0l1 SEQ_007 at the Echo exit when MSK is the last errand', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 230,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 3,
                quests = { { id = MAN0L1, phase = 7, counters = { 1, 3 } } },
            })
        p.player:seedCharVar('Quest[110002]Prog', 7)
        p:trigger(actorId(230, 'Echo_Exit_Trigger'), 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent060')
        p:advanceEvent()
            :expectSucceeded()
            :expectNoDelegatedEvent('processEvent033')
            :expectOpcode(OP_GAME_MESSAGE_WITHOUT_ACTOR)
            :expectEnd()
        p:assertCounter(MAN0L1, 1, 4)
        p:assertNamedFlag(MAN0L1, 'LeftMaraudersGuild', true)
        p:assertPrivateAreaType(0)
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 7)
    end)

    it('completes Man0l1 SEQ_007 at Charlys when CUL is the last errand', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 230,
                quests = { { id = MAN0L1, phase = 7, counters = { 0, 4 } } },
            })
        p.player:seedCharVar('Quest[110002]Prog', 7)
        p:trigger(actorId(230, 'Charlys'), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent030')
        p:advanceEvent()
            :expectSucceeded()
            :expectNoDelegatedEvent('processEvent033')
            :expectEnd()
        p:assertCounter(MAN0L1, 0, 1)
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 7)

        -- The live client answers a pearl read only with fresh event starts,
        -- so the advance must land inside the read itself.
        p:trigger(npcLsCommandActorId, 'commandContent', 'command', 0)
            :expectSucceeded()
            :expectOpcode(OP_GAME_MESSAGE_DISPID)
            :expectEnd()
        p:assertPhase(MAN0L1, 35)
        assert(p.player:getCharVar('Quest[110002]Prog') == 35,
            'the pearl advance must write prog with the journal phase')
        p:assertQuestEnpc(MAN0L1, 1000153, 1)
        p:trigger(npcLsCommandActorId, 'commandContent', 'command', 0)
            :expectSucceeded()
            :expectOpcode(OP_GAME_MESSAGE_DISPID)
        p:trigger(npcLsCommandActorId, 'commandContent', 'command', 0)
            :expectSucceeded()
            :expectOpcode(OP_GAME_MESSAGE_DISPID)
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 35)
    end)

    -- The stranded-pearl self-heal: a character whose pearl was consumed
    -- before the advance landed reaches SEQ_035 through Baderon's talk.
    it('heals a consumed-pearl SEQ_007 character through the Baderon talk', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 133,
                quests = { { id = MAN0L1, phase = 7, counters = { 1, 4 } } },
            })
        p.player:seedCharVar('Quest[110002]Prog', 7)
        p:trigger(limsaBaderonActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent027_3')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPhase(MAN0L1, 35)
        assert(p.player:getCharVar('Quest[110002]Prog') == 35,
            'the Baderon talk must self-heal a stranded errands-done character')
    end)

    it('does not skip the SEQ_007 guild errands on a stale Path-Companion pearl', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 133,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 2,
                quests = { { id = MAN0L1, phase = 0 } },
            })
        -- The linkshell command resolves the active quest from the stored
        -- Prog lane, not the journal cache.
        p.player:seedCharVar('Quest[110002]Prog', 0)

        p:trigger(limsaBaderonActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded()
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 3)
        p.player:seedCharVar('Quest[110002]Prog', 7)

        p:trigger(npcLsCommandActorId, 'commandContent', 'command', 0)
            :expectSucceeded()
            :expectOpcode(OP_GAME_MESSAGE_DISPID)
            :expectEnd()
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 3)
        p:assertCounter(MAN0L1, 0, 0)
        p:assertCounter(MAN0L1, 1, 0)

        p:trigger(npcLsCommandActorId, 'commandContent', 'command', 0)
            :expectSucceeded()
            :expectEnd()
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 3)
    end)

    it('drives Man0l1 SEQ_035: report to the FSH guild (Nnmulika)', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 230,
                quests = { { id = MAN0L1, phase = 35 } },
            })
        p.player:seedCharVar('Quest[110002]Prog', 35)
        p:trigger(actorId(230, 'Nnmulika'), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent600')
        p:advanceEvent():expectSucceeded()
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 40)
        p:assertPrivateAreaType(5)
    end)

    it('drives Man0l1 SEQ_040: the Sisipu hand-signal emote lesson', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 230,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 5,
                quests = { { id = MAN0L1, phase = 40, counters = { 0, 0, 0 } } },
            })
        p.player:seedCharVar('Quest[110002]Prog', 40)
        local sisipuEmoteActorId = actorId(230, 'Man0l1_Fsh_Sisipu')

        p:trigger(sisipuEmoteActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent601_1')
        p:advanceEvent():expectSucceeded()
        p:assertCounter(MAN0L1, 2, 1)

        p:trigger(sisipuEmoteActorId, 'emoteDefault2', 'emote')
            :expectSucceeded()
        p:advanceTime(2.5):expectDelegatedEvent('processEvent601_8')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEvent601_1')
        p:advanceEvent():expectSucceeded()
        p:assertCounter(MAN0L1, 2, 1)

        p:trigger(sisipuEmoteActorId, 'emoteDefault6', 'emote')
            :expectSucceeded()
        p:advanceTime(2.5):expectDelegatedEvent('processEvent601_8')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEvent601_1')
        p:advanceEvent():expectSucceeded()
        p:assertCounter(MAN0L1, 2, 1):assertPhase(MAN0L1, 40)

        p:trigger(sisipuEmoteActorId, 'emoteDefault9', 'emote')
            :expectSucceeded()
            :expectEnd()
            :expectNoDelegatedEvent('processEvent601_8')
        p:assertCounter(MAN0L1, 2, 1)

        p:trigger(sisipuEmoteActorId, 'emoteDefault1', 'emote')
            :expectSucceeded()
        p:advanceTime(2.5):expectDelegatedEvent('processEvent601_7')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEvent601_2')
        p:advanceEvent():expectSucceeded()
        p:assertCounter(MAN0L1, 2, 2)

        p:trigger(sisipuEmoteActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent601_2')
        p:advanceEvent():expectSucceeded()
        p:assertCounter(MAN0L1, 2, 2)

        local order =
        {
            'emoteDefault2', 'emoteDefault3', 'emoteDefault4', 'emoteDefault5',
        }
        for i, emote in ipairs(order) do
            p:trigger(sisipuEmoteActorId, emote, 'emote')
                :expectSucceeded()
            p:advanceTime(2.5)
                :expectDelegatedEvent('processEvent601_7')
            p:advanceEvent()
                :expectSucceeded()
                :expectDelegatedEvent('processEvent601_' .. (i + 2))
            p:advanceEvent():expectSucceeded()
            p:assertCounter(MAN0L1, 2, i + 2)
        end

        p:assertCounter(MAN0L1, 2, 6):assertPhase(MAN0L1, 40)

        p:trigger(sisipuEmoteActorId, 'emoteDefault6', 'emote')
            :expectSucceeded()
        p:advanceTime(2.5):expectDelegatedEvent('processEvent602')
        p:advanceEvent():expectSucceeded()
        p:assertHasQuest(MAN0L1):assertPhase(MAN0L1, 48)
        p:assertPrivateAreaType(0)
    end)

    -- onStart's transition must declare cause = 'coroutineComplete': an
    -- 'immediate' cause is rejected mid-coroutine and aborts the batch
    -- before the warp, stranding the accept with no quest. Drives the real
    -- offer resume through the engine's provenance check.
    it('accepts Legends Adrift from Baderon on the resumed offer scene', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 133,
                mainSkill = 3,
                level = 8,
                quests = {},
                completed = { SHAPELESS_MELODY, MAN0L1 },
            })

        -- The harness streams the production spawn rows, so the offer NPC is
        -- the seeded zone-133 Baderon rather than a fixture actor.
        p:trigger(p.app:scriptActorId(133, 'Baderon'), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent200')

        p:advanceEvent():expectSucceeded()

        p:assertHasQuest(LEGENDS_ADRIFT):assertPhase(LEGENDS_ADRIFT, 0)
        p:assertZone(133):assertPrivateAreaType(3)
    end)

    -- Each Mealvaan's Gate advance warps inside the hook that applies it. The
    -- Echo cast spawns from the ENpc state the session holds at that moment,
    -- and the zone-in refresh that follows a warp rebuilds the state from
    -- scratch, so a stale spawn marker is only cleared by a refresh queued in
    -- the advancing hook itself; a warp without a zone change gets no other
    -- refresh at all. The state therefore has to be current once each
    -- advancing hook has settled.
    it('refreshes the Mealvaan\'s Gate ENpc state before each warp', function()
        local PTAHJHA = bahamut.enpcClass.PTAHJHA
        local LOWER = bahamut.enpcClass.TRIGGER_ACN_LOWER
        local UPPER = bahamut.enpcClass.TRIGGER_ACN_UPPER
        local NOT_REGISTERED = -1
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 230,
                mainSkill = 3,
                level = 8,
                quests = { { id = LEGENDS_ADRIFT, phase = 90 } },
                completed = { SHAPELESS_MELODY, MAN0L1 },
            })
        p.player:seedCharVar('Quest[110003]Prog', 90)
        local ptahjhaActorId = p.app:scriptActorId(230, 'Ptahjha')
        local acnLowerTriggerActorId = p.app:scriptActorId(230, 'Man1l0_Echo3_Push_Lower', 'PrivateAreaMasterPast', 7)
        local acnUpperTriggerActorId = p.app:scriptActorId(230, 'Man1l0_Echo3_Push_Upper', 'PrivateAreaMasterPast', 7)
        assert(ptahjhaActorId ~= 0 and acnLowerTriggerActorId ~= 0 and acnUpperTriggerActorId ~= 0,
            'the Mealvaan\'s Gate cast should resolve from the production spawn rows')
        p:assertQuestEnpc(LEGENDS_ADRIFT, PTAHJHA, bahamut.questIcon.MAP)

        p:trigger(ptahjhaActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent2000')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(LEGENDS_ADRIFT, 100):assertZone(230):assertPrivateAreaType(7)
        -- P'tahjha's marker must not follow her Echo copy into the instance.
        p:assertQuestEnpc(LEGENDS_ADRIFT, PTAHJHA, NOT_REGISTERED)
        p:assertQuestEnpc(LEGENDS_ADRIFT, LOWER, bahamut.questIcon.HIDE)
        p:assertQuestEnpc(LEGENDS_ADRIFT, UPPER, NOT_REGISTERED)

        p:trigger(acnLowerTriggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent2001')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(LEGENDS_ADRIFT, 110):assertPrivateAreaType(7)
        -- The lower push warps within the instance: this is the only refresh
        -- the upper trigger's push condition can come from.
        p:assertQuestEnpc(LEGENDS_ADRIFT, LOWER, NOT_REGISTERED)
        p:assertQuestEnpc(LEGENDS_ADRIFT, UPPER, bahamut.questIcon.HIDE)

        p:trigger(acnUpperTriggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent2002')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(LEGENDS_ADRIFT, 120):assertZone(230):assertPrivateAreaType(0)
        p:assertQuestEnpc(LEGENDS_ADRIFT, UPPER, NOT_REGISTERED)
        p:assertQuestEnpc(LEGENDS_ADRIFT, PTAHJHA, bahamut.questIcon.NONE)
    end)
end)

describe('Treasures of the Main director (Man0l1 escort completion)', function()
    -- The escort waiter is a director surface, so it loads through the shared
    -- entity sandbox: the same host stand-in every converted quest file drives.
    local msq_entity = bahamut.test.msq.entity
    local makeSandbox = msq_entity.makeSandbox
    local loadEntity = msq_entity.loadEntity
    local drive = msq_entity.drive
    local callsContain = msq_entity.callsContain
    local callsMatch = msq_entity.callsMatch

    local function call_index(rec, pattern)
        for i, call in ipairs(rec.calls) do
            if call:find(pattern, 1, true) then return i end
        end

        return nil
    end

    local questPath = 'scripts/quests/main_scenario/Limsa_Lominsa/02_Treasures_of_the_Main.lua'

    -- The waiter only advances inside the escort duty, so every drive below
    -- starts at the phase it is meant to resume in.
    local function driveWaiter(phase)
        local env, rec, player, actor = makeSandbox()
        rec.phase = phase
        rec.prog = phase
        drive(loadEntity(questPath, env), player, actor)
        return rec
    end

    it('dismisses the Now Loading veil before closing the kick', function()
        local rec = driveWaiter(50)
        local iVeil = call_index(rec, 'delegateEvent:questBaseRewardSeting')
        assert(iVeil,
            'director should delegate questBaseRewardSeting (the slot-66 fade '
            .. 'is the only dismissal of the kicked noticeEvent veil)')
        local iEnd = call_index(rec, 'endEvent')
        assert(iEnd and iVeil < iEnd,
            'the veil dismissal must precede the first endEvent, got veil='
            .. tostring(iVeil) .. ' end=' .. tostring(iEnd))
    end)

    it('parks on escortComplete as its only signal', function()
        local rec = driveWaiter(50)
        assert(#rec.signals == 1,
            'director should yield exactly 1 signal, got ' .. #rec.signals
            .. ' (' .. table.concat(rec.signals, ',') .. ')')
        assert(rec.signals[1] == 'escortComplete',
            'director should park on escortComplete, got '
            .. tostring(rec.signals[1]))
    end)

    it('runs the completion beat after escortComplete', function()
        local rec = driveWaiter(50) -- SEQ_050: the live escort duty
        assert(#rec.waits == 1 and rec.waits[1] == 2,
            'director should wait(2) exactly once after escortComplete, got '
            .. #rec.waits .. ' waits (first=' .. tostring(rec.waits[1]) .. ')')
        assert(callsContain(rec, 'kickEventContinue:noticeEvent'),
            'director should reopen the noticeEvent context')
        assert(callsMatch(rec, 'delegateEvent:processEvent605'),
            'director should delegate the processEvent605 arrival echo')
        assert(callsContain(rec, 'nextPhase:55'),
            'director should advance the quest to SEQ_055 (lighthouse)')
        assert(callsContain(rec, 'transition:escort:complete'),
            'the completion beat should advance at the escort:complete milestone')
        assert(rec.transitionCause == 'coroutineComplete',
            'a signal resume completes through coroutineComplete, got '
            .. tostring(rec.transitionCause))
        assert(callsContain(rec, 'contentFinished'),
            'director should call player:getZone():contentFinished()')
        assert(callsMatch(rec, 'changeZone:128:PrivateAreaMasterPast'),
            'director should changeZone to zone 128 (PrivateAreaMasterPast)')

        local iPhase = call_index(rec, 'nextPhase:55')
        local iFinished = call_index(rec, 'contentFinished')
        local iZone = call_index(rec, 'changeZone:128')
        assert(iPhase and iFinished and iZone,
            'completion beat should record nextPhase, contentFinished, changeZone')
        assert(iPhase < iZone and iFinished < iZone,
            'nextPhase(55) and contentFinished must precede changeZone')

        local iUnbound = call_index(rec, 'sendGameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY)
        assert(iUnbound,
            'completion beat should send the unbound-from-duty line (50012)')
        assert(iPhase < iUnbound and iUnbound < iZone,
            '50012 must be sent after nextPhase(55) and before changeZone')
    end)

    it('no-ops a stale escortComplete after a failed run', function()
        -- SEQ_048: escortFail reset + eject; the waiter must not advance.
        local rec = driveWaiter(48)
        assert(not callsContain(rec, 'nextPhase:55'),
            'a resume outside the escort phase must not advance to SEQ_055; calls: '
            .. table.concat(rec.calls, ','))
        assert(not callsMatch(rec, 'changeZone:128'),
            'a resume outside the escort phase must not change zone; calls: '
            .. table.concat(rec.calls, ','))
    end)
end)

describe('Man0l1 escort content walkthrough', function()
    local MAN0L1 = bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN
    local SEQ_ESCORT = 50
    local SEQ_LIGHTHOUSE = 55

    it('completes the escort on escortComplete: SEQ_050 -> SEQ_055 in zone 128', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 128,
                quests = { { id = MAN0L1, phase = SEQ_ESCORT } },
            })
        p.player:seedCharVar('Quest[110002]Prog', SEQ_ESCORT)
        local directorId = p:seedDirector('Quest/QuestDirectorMan0l101')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')
        p:seedContentArea(directorId, 'SimpleContentMan0l101')

        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p.player:updateEvent(directorId, 5) -- answer the veil delegate -> endEvent + signal park
        p:assertWaitSignal('escortComplete')

        p:tickContentUpdate():tickContentUpdate():tickContentUpdate()
        p:assertWaitSignal('escortComplete')
        p:assertPhase(MAN0L1, SEQ_ESCORT)

        p:driveSignal('escortComplete')         -- resume signal -> wait(2) park
        p:advanceTime(2.0)                      -- resume wait(2) -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> processEvent605 park
            :expectSucceeded()
            :expectDelegatedEvent('processEvent605')
        p.player:updateEvent(directorId, 5) -- resume delegate -> nextPhase(55) + warp

        p:assertPhase(MAN0L1, SEQ_LIGHTHOUSE)
        p:assertZone(128):assertPrivateAreaType(2)
    end)
end)

describe('SimpleContentMan0l101 escort onUpdate contract', function()
    dofile('scripts/enum/battle_npc_spawn.lua')
    dofile('scripts/utils/utils.lua')

    local contentPath = 'scripts/instances/quests/Lower_La_Noscea/Treasures_of_the_Main.lua'

    local SPAWN_BASE = 20000
    local RING_ID = SPAWN_BASE + 128009
    local SISIPU_ID = 30001
    local PLAYER_ID = 40001
    local MOB_BASE = 50000
    local WORLD_MASTER_ID = 1000
    local QUEST_ACTOR_ID = 2700193202

    local RUN_STEP = 6.8
    local SEQ_048 = 48
    local ESCORT_LIMIT_MINUTES = 30
    local TEXT_PROTECT = bahamut.gameMessage.PROTECT_FROM_HARM
    local TEXT_BOUND = bahamut.gameMessage.BOUND_BY_DUTY
    local TEXT_TIME = bahamut.gameMessage.TIME_REMAINING
    local TEXT_UNBOUND = bahamut.gameMessage.UNBOUND_FROM_DUTY
    local DIALOGUE_DUTY = bahamut.questText.treasuresOfTheMain.DUTY_START
    local DIALOGUE_DAWDLE = bahamut.questText.treasuresOfTheMain.DAWDLE
    local DIALOGUE_ARRIVAL = bahamut.questText.treasuresOfTheMain.ARRIVAL

    local function approx(a, b, eps)
        return math.abs(a - b) <= (eps or 0.001)
    end

    local function makeActor(id, x, y, z)
        local a =
        {
            actorId = id,
            positionX = x or 0,
            positionY = y or 0,
            positionZ = z or 0,
            moves = {},
            markerRefreshes = 0,
            _engaged = false,
            _hp = 100,
            _maxHp = 100,
        }
        a.moveTo = function(self, tx, ty, tz, rot, state)
            self.moves[#self.moves + 1] =
            { x = tx, y = ty, z = tz, rot = rot, state = state }
            self.positionX, self.positionY, self.positionZ = tx, ty, tz
        end
        a.refreshMapMarker = function(self) self.markerRefreshes = self.markerRefreshes + 1 end
        a.isEngaged = function(self) return self._engaged == true end
        a.getHP = function(self) return self._hp end
        a.getMaxHP = function(self) return self._maxHp end
        a.setMod = function(_self, _mod, _val) end
        return a
    end

    local function opCount(rec, pred)
        local n = 0
        for _, op in ipairs(rec.ops) do
            if pred(op) then n = n + 1 end
        end

        return n
    end

    local function opIndex(rec, pred)
        for i, op in ipairs(rec.ops) do
            if pred(op) then return i end
        end

        return nil
    end

    local function isMsg(id) return function(o) return o.tag == 'msg' and o.id == id end end
    local function isPhase(phase)
        return function(o)
            return o.tag == 'setphase' and o.phase == phase
                and o.questActorId == QUEST_ACTOR_ID
        end
    end
    local function isTag(tag) return function(o) return o.tag == tag end end

    local function makeWorld()
        local rec = { ops = {} }

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print',
                'error', 'assert', 'pcall', 'xpcall', 'setmetatable',
                'getmetatable', 'rawget', 'rawset', 'rawequal', 'unpack',
            }) do
            env[name] = _G[name]
        end

        local worldManager = {}
        worldManager.spawnBattleNpcById = function(bnpcId, _area)
            return { actorId = SPAWN_BASE + bnpcId }
        end
        worldManager.warpToPublicArea = function(_self, actor, x, y, z, rot)
            assert(type(actor) == 'table' and actor.actorId ~= nil,
                'warpToPublicArea requires the player as its leading argument')
            rec.ops[#rec.ops + 1] =
            {
                tag = 'warp',
                actorId = actor.actorId,
                x = x,
                y = y,
                z = z,
                rot = rot,
            }
        end

        env.getWorldMaster = function() return { actorId = WORLD_MASTER_ID } end
        env.getWorldManager = function() return worldManager end
        env.sendSignal = function(name)
            rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
        end
        env.bahamut =
        {
            modifier = { MINIMUM_HP_LOCK = 114 },
            messageType = bahamut.messageType,
            gameMessage = bahamut.gameMessage,
            displayName = bahamut.displayName,
            battleNpcSpawn = bahamut.battleNpcSpawn,
            dutyTrails = bahamut.dutyTrails,
            actorId = bahamut.actorId,
            quest = bahamut.quest,
            questText = bahamut.questText,
            ally =
            {
                engageTarget = function(actor, target)
                    rec.ops[#rec.ops + 1] =
                    {
                        tag = 'engage',
                        actor = actor and actor.actorId,
                        target = target and target.actorId,
                    }
                end,
            },
        }
        env.bahamut.utils = bahamut.utils

        local area = { runId = 1, _players = {}, _mobs = {}, _allies = {} }
        area.getPlayers = function(self)
            local i = 0
            return function()
                i = i + 1
                return self._players[i]
            end
        end
        area.getMobs = function(self) return self._mobs end
        area.getAllies = function(self) return self._allies end
        area.sendGameMessage = function(_self, owner, id, _logType, param)
            rec.ops[#rec.ops + 1] =
            { tag = 'msg', owner = owner, id = id, param = param }
        end
        area.sendGameMessageLocalizedDisplayName =
            function(_self, owner, id, _logType, displayId)
                rec.ops[#rec.ops + 1] =
                { tag = 'msgLoc', owner = owner, id = id, displayId = displayId }
            end
        area.setQuestPhase = function(_self, questActorId, phase)
            rec.ops[#rec.ops + 1] =
            { tag = 'setphase', questActorId = questActorId, phase = phase }
        end
        area.contentFinished = function(_self)
            rec.ops[#rec.ops + 1] = { tag = 'contentFinished' }
        end

        local chunk, err = loadfile(contentPath)
        assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        local content = chunk()
        assert(type(content) == 'table',
            'content chunk should return a table, got ' .. type(content))
        assert(type(content.onUpdate) == 'function',
            'content should expose onUpdate, got ' .. type(content.onUpdate))

        local player = makeActor(PLAYER_ID, 0, 0, 0)
        local director = { addMember = function(_self, _member) end }

        -- onCreate pins the ring id without adding recorded operations.
        content.onCreate(player, area, director)

        local sisipu = makeActor(SISIPU_ID, 0, 0, 0)
        local ring = makeActor(RING_ID, 0, 0, 0)

        local w =
        {
            content = content,
            env = env,
            rec = rec,
            area = area,
            player = player,
            sisipu = sisipu,
            ring = ring,
            director = director,
        }
        w.setScene = function(playerPos, sisipuPos, mobs, allies)
            player.positionX, player.positionY, player.positionZ =
                playerPos.x, playerPos.y, playerPos.z
            sisipu.positionX, sisipu.positionY, sisipu.positionZ =
                sisipuPos.x, sisipuPos.y, sisipuPos.z
            ring.positionX, ring.positionY, ring.positionZ =
                sisipuPos.x, sisipuPos.y, sisipuPos.z
            area._players = { player }
            area._mobs = mobs or {}
            area._allies = allies or { sisipu, ring }
        end
        w.tick = function() content.onUpdate(player, area) end
        return w
    end

    it('exposes the 78-point trail and the arrival goal', function()
        local w = makeWorld()
        assert(#bahamut.dutyTrails.treasuresOfTheMain == 78,
            'TRAIL should carry 78 breadcrumbs, got ' .. #bahamut.dutyTrails.treasuresOfTheMain)
        local first = bahamut.dutyTrails.treasuresOfTheMain[1]
        assert(approx(first.x, -63.25) and approx(first.y, 33.16)
            and approx(first.z, 164.51), 'TRAIL[1] should be the warp anchor')
        local last = bahamut.dutyTrails.treasuresOfTheMain[78]
        assert(approx(last.x, 136.44) and approx(last.y, 60.70)
            and approx(last.z, 1324.01), 'TRAIL[78] should reach Oschons Torch')
        local g = w.content.ARRIVAL_GOAL
        assert(approx(g.x, 137.44) and approx(g.y, 60.33) and approx(g.z, 1322.0),
            'ARRIVAL_GOAL should be the SEQ_055 camp point')
    end)

    it('opens with the protect/bound/time banners then the duty dialogue', function()
        local w = makeWorld()
        local s = bahamut.dutyTrails.treasuresOfTheMain[1]
        w.setScene({ x = s.x, y = s.y, z = s.z + 3 }, { x = s.x, y = s.y, z = s.z },
            {}, nil)
        w.tick()
        local iProtect = opIndex(w.rec, function(o)
            return o.tag == 'msg' and o.id == TEXT_PROTECT
        end)
        local iBound = opIndex(w.rec, isMsg(TEXT_BOUND))
        local iTime = opIndex(w.rec, function(o)
            return o.tag == 'msg' and o.id == TEXT_TIME and o.param == ESCORT_LIMIT_MINUTES
        end)
        local iDuty = opIndex(w.rec, isMsg(DIALOGUE_DUTY))
        assert(iProtect and iBound and iTime and iDuty,
            'all four first-sighting sends should fire on the first tick')
        assert(iProtect < iBound and iBound < iTime and iTime < iDuty,
            'banner order must be 51005 -> 50011 -> 25018(30) -> dutyStart 105')
        -- 51005 carries Sisipu's actor id so the client resolves her name.
        assert(w.rec.ops[iProtect].param == SISIPU_ID,
            '51005 must carry Sisipu actorId, got '
            .. tostring(w.rec.ops[iProtect].param))
        -- The duty dialogue is a quest-sheet line owned by the quest actor.
        assert(w.rec.ops[iDuty].owner == QUEST_ACTOR_ID,
            'dutyStart dialogue should be owned by the quest actor')
    end)

    it('steps Sisipu toward the next breadcrumb and skips the one she stands on', function()
        local w = makeWorld()
        local a = bahamut.dutyTrails.treasuresOfTheMain[3]
        local b = bahamut.dutyTrails.treasuresOfTheMain[4]
        w.setScene({ x = a.x, y = a.y, z = a.z + 2 }, { x = a.x, y = a.y, z = a.z },
            {}, nil)
        local sx, sz = w.sisipu.positionX, w.sisipu.positionZ
        w.tick()
        assert(#w.sisipu.moves == 1,
            'Sisipu should record exactly one trail moveTo, got ' .. #w.sisipu.moves)
        local mv = w.sisipu.moves[1]
        assert(mv.state == 2, 'the trail moveTo must run (moveState 2), got ' .. tostring(mv.state))
        local stepLen = math.sqrt((mv.x - sx) ^ 2 + (mv.z - sz) ^ 2)
        assert(approx(stepLen, RUN_STEP, 0.05),
            'the step should be one RUN_STEP (6.8), got ' .. stepLen)
        assert(approx(mv.y, b.y, 0.001), 'the step Y should be breadcrumb 4 ground Y')
        local dBefore = math.sqrt((b.x - sx) ^ 2 + (b.z - sz) ^ 2)
        local dAfter = math.sqrt((b.x - mv.x) ^ 2 + (b.z - mv.z) ^ 2)
        assert(dAfter < dBefore, 'the step should move Sisipu closer to breadcrumb 4')
    end)

    it('holds Sisipu and dawdles when the player outruns the leash', function()
        local w = makeWorld()
        local s = bahamut.dutyTrails.treasuresOfTheMain[1]
        w.setScene({ x = s.x, y = s.y, z = s.z + 100 }, { x = s.x, y = s.y, z = s.z },
            {}, nil)
        w.tick()
        assert(#w.sisipu.moves == 0,
            'Sisipu must not trail-step while the player is beyond leash')
        assert(#w.ring.moves == 1,
            'the ring must still be placed on a leash-hold tick')
        assert(opCount(w.rec, isMsg(DIALOGUE_DAWDLE)) == 1,
            'exactly one dawdle dialogue on the first leash tick')
        w.tick()
        assert(#w.sisipu.moves == 0, 'Sisipu still holds on the second leash tick')
        assert(#w.ring.moves == 1, 'the ring stays put while Sisipu holds')
        assert(opCount(w.rec, isMsg(DIALOGUE_DAWDLE)) == 1,
            'the dawdle dialogue is rate-limited to one per dialogue interval')
    end)

    it('engages exactly one biter at an ambush point', function()
        local w = makeWorld()
        local px, py, pz = 100, 10, 100
        local inBiter = makeActor(MOB_BASE + 1, px + 5, py, pz) -- 5 from player: inside engage radius
        local far1 = makeActor(MOB_BASE + 2, px + 300, py, pz)
        local far2 = makeActor(MOB_BASE + 3, px, py, pz + 300)
        w.setScene({ x = px, y = py, z = pz }, { x = px + 4, y = py, z = pz },
            { inBiter, far1, far2 }, nil)
        w.tick()
        assert(opCount(w.rec, function(o)
            return o.tag == 'engage' and o.actor == inBiter.actorId
        end) == 1, 'the in-range biter should be engaged exactly once')
        assert(opCount(w.rec, function(o)
            return o.tag == 'engage' and o.actor == far1.actorId
        end) == 0 and opCount(w.rec, function(o)
            return o.tag == 'engage' and o.actor == far2.actorId
        end) == 0, 'far biters at other ambush points must not engage')
        local pull = opIndex(w.rec, function(o)
            return o.tag == 'engage' and o.actor == inBiter.actorId
        end)
        assert(w.rec.ops[pull].target == PLAYER_ID,
            'the first ambush biter pulls onto the player')
    end)

    it('moves the ring only when Sisipu moves, walking only on the unobstructed tick', function()
        local w = makeWorld()
        local s = bahamut.dutyTrails.treasuresOfTheMain[1]
        local px, py, pz = s.x, s.y, s.z
        w.setScene({ x = px, y = py, z = pz + 3 }, { x = px, y = py, z = pz }, {}, nil)
        w.tick()
        assert(#w.sisipu.moves == 1, 'Sisipu walks on the unobstructed tick')
        local ringMoves = #w.ring.moves
        assert(ringMoves > 0, 'the ring follows the walking tick')
        local biter = makeActor(MOB_BASE + 1, px + 8, py, pz + 3)
        w.area._mobs = { biter }
        w.tick()
        assert(#w.ring.moves == ringMoves, 'the ring holds on the contested-hold tick')
        assert(#w.sisipu.moves == 1, 'Sisipu holds (no new trail step) while contested')
        w.area._mobs = {}
        w.player.positionZ = pz + 100
        w.tick()
        assert(#w.ring.moves == ringMoves, 'the ring holds on the leash-hold tick')
        assert(#w.sisipu.moves == 1, 'Sisipu holds (no new trail step) beyond leash')
    end)

    it('moves the ring to the commanded step and refreshes its marker once', function()
        local w = makeWorld()
        local s = bahamut.dutyTrails.treasuresOfTheMain[1]
        w.setScene({ x = s.x, y = s.y, z = s.z + 3 }, { x = s.x, y = s.y, z = s.z }, {}, nil)
        w.tick()
        w.player.positionX, w.player.positionY, w.player.positionZ =
            w.sisipu.positionX, w.sisipu.positionY, w.sisipu.positionZ + 3
        local sisipuMoves, ringMoves, refreshes = #w.sisipu.moves, #w.ring.moves, w.ring.markerRefreshes
        w.tick()
        assert(#w.sisipu.moves == sisipuMoves + 1, 'Sisipu takes one trail step')
        assert(#w.ring.moves == ringMoves + 1, 'the ring moves once on the walking tick')
        assert(w.ring.markerRefreshes == refreshes + 1, 'the marker is refreshed once per ring move')
        local step = w.sisipu.moves[#w.sisipu.moves]
        local ringStep = w.ring.moves[#w.ring.moves]
        assert(approx(ringStep.x, step.x) and approx(ringStep.y, step.y) and approx(ringStep.z, step.z),
            'the ring must go to the commanded position, not the previous one')
    end)

    it('signals escortComplete exactly once on arrival', function()
        local w = makeWorld()
        local g = w.content.ARRIVAL_GOAL
        w.setScene({ x = g.x, y = g.y, z = g.z }, { x = g.x, y = g.y, z = g.z - 3 },
            {}, nil)
        for _ = 1, 3 do w.tick() end

        assert(opCount(w.rec, isTag('signal')) == 1,
            'escortComplete should fire exactly once across repeated post-arrival ticks')
        local sig = opIndex(w.rec, isTag('signal'))
        assert(w.rec.ops[sig].name == 'escortComplete',
            'the signal name should be escortComplete')
        assert(opCount(w.rec, isMsg(DIALOGUE_ARRIVAL)) == 1,
            'the arrival dialogue should fire exactly once')
    end)

    it('fails to SEQ_048 with no signal when the timer expires', function()
        local w = makeWorld()
        local s = bahamut.dutyTrails.treasuresOfTheMain[1]
        w.setScene({ x = s.x, y = s.y, z = s.z + 100 }, { x = s.x, y = s.y, z = s.z },
            {}, nil)
        for _ = 1, 1805 do w.tick() end

        assert(opCount(w.rec, isTag('warp')) == 1,
            'the fail warp should fire exactly once (state.done latches), got '
            .. opCount(w.rec, isTag('warp')))
        local iPhase = opIndex(w.rec, isPhase(SEQ_048))
        local iUnbound = opIndex(w.rec, isMsg(TEXT_UNBOUND))
        local iFin = opIndex(w.rec, isTag('contentFinished'))
        local iWarp = opIndex(w.rec, isTag('warp'))
        assert(iPhase and iUnbound and iFin and iWarp,
            'the fail flow should record setQuestPhase, 50012, contentFinished, warp')
        assert(iPhase < iUnbound and iUnbound < iFin and iFin < iWarp,
            'fail order must be setQuestPhase(48) -> 50012 -> contentFinished -> warpToPublicArea')
        assert(opCount(w.rec, isTag('signal')) == 0,
            'the timer fail path must NOT send escortComplete')
    end)

    it('fails when Sisipu drops from the ally roster after being seen', function()
        local w = makeWorld()
        local s = bahamut.dutyTrails.treasuresOfTheMain[1]
        w.setScene({ x = s.x, y = s.y, z = s.z + 3 }, { x = s.x, y = s.y, z = s.z },
            {}, nil)
        w.tick() -- tick 1: Sisipu present -> the sawEscort latch arms.
        w.area._allies = { w.ring }
        w.tick()
        local iPhase = opIndex(w.rec, isPhase(SEQ_048))
        local iUnbound = opIndex(w.rec, isMsg(TEXT_UNBOUND))
        local iFin = opIndex(w.rec, isTag('contentFinished'))
        local iWarp = opIndex(w.rec, isTag('warp'))
        assert(iPhase and iUnbound and iFin and iWarp,
            'Sisipu death should run the full fail flow')
        assert(iPhase < iUnbound and iUnbound < iFin and iFin < iWarp,
            'the death fail order must match the timer fail order')
        assert(opCount(w.rec, isTag('warp')) == 1, 'the fail warp fires once')
        assert(opCount(w.rec, isTag('signal')) == 0,
            'the death fail path must NOT send escortComplete')
    end)
end)

describe('SimpleContentMan2l001 duel onUpdate contract', function()
    dofile('scripts/enum/battle_npc_spawn.lua')

    local contentPath = 'scripts/instances/quests/Rhotano_Sea/Never_the_Twain_Shall_Meet.lua'

    local SPAWN_BASE = 20000
    -- Zone 192 mob_spawn_locations rows (data/enums/battle_npc_spawn.yaml).
    local EMERICK_BNPC_ID = 192000
    local MERODAULYN_BNPC_ID = 192001
    local EMERICK_ID = SPAWN_BASE + EMERICK_BNPC_ID
    local MERODAULYN_ID = SPAWN_BASE + MERODAULYN_BNPC_ID
    local PLAYER_ID = 40001 -- roster player: area:getPlayers() entry, engage target
    -- Hook and roster objects share an actor id but expose different methods
    -- (SimpleContentMan0u101 coliseum precedent in uldah.lua).
    local HOOK_ID = PLAYER_ID
    local WORLD_MASTER_ID = 1000
    local NEVER_THE_TWAIN_SHALL_MEET = bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET

    local TEXT_BOUND = bahamut.gameMessage.BOUND_BY_DUTY
    local TEXT_UNBOUND = bahamut.gameMessage.UNBOUND_FROM_DUTY
    local TEXT_TIME = bahamut.gameMessage.TIME_REMAINING
    local TEXT_ENGAGED = bahamut.gameMessage.MOB_ENGAGED
    local TEXT_DEFEATED = bahamut.gameMessage.MOB_DEFEATED
    local DUEL_LIMIT_S = 30 * 60
    local AFTER_WIN_GRACE_S = 15 * 60
    local IDLE_START_S = 60
    local MINIMUM_HP_LOCK = 114

    local function approx(a, b, eps)
        return type(a) == 'number' and math.abs(a - b) <= (eps or 0.001)
    end

    local function isTag(tag) return function(o) return o.tag == tag end end
    local function isMsgId(id) return function(o) return o.tag == 'msg' and o.id == id end end
    local function isMsgParam(id, param)
        return function(o) return o.tag == 'msg' and o.id == id and o.param == param end
    end
    local function isMsgLoc(id, displayId)
        return function(o) return o.tag == 'msgLoc' and o.id == id and o.displayId == displayId end
    end
    local function isAnyMsg(id)
        return function(o) return (o.tag == 'msg' or o.tag == 'msgLoc') and o.id == id end
    end
    local function isSignal(name) return function(o) return o.tag == 'signal' and o.name == name end end
    local function isEngage(actorId, targetId)
        return function(o) return o.tag == 'engage' and o.actor == actorId and o.target == targetId end
    end
    local function isSetMod(actorId)
        return function(o) return o.tag == 'setmod' and o.actorId == actorId and o.mod == MINIMUM_HP_LOCK end
    end
    local function isChangeState(actorId, state)
        return function(o) return o.tag == 'changestate' and o.actorId == actorId and o.state == state end
    end
    local function isSetCharVar(name, value)
        return function(o) return o.tag == 'setCharVar' and o.name == name and o.value == value end
    end
    local function isHookHeal()
        return function(o) return o.tag == 'sethp' and o.surface == 'hook' and o.actorId == HOOK_ID and o.hp == 100 end
    end

    local function opCount(rec, pred)
        local n = 0
        for _, op in ipairs(rec.ops) do
            if pred(op) then n = n + 1 end
        end

        return n
    end

    local function opIndex(rec, pred)
        for i, op in ipairs(rec.ops) do
            if pred(op) then return i end
        end

        return nil
    end

    -- Roster actor (area:getPlayers()/getMobs() shape). The roster player
    -- carries the `target` field the engine exposes while the player's attack
    -- is active on a content actor.
    local function makeActor(id, rec, x, y, z)
        local a =
        {
            actorId = id,
            positionX = x or 0,
            positionY = y or 0,
            positionZ = z or 0,
            target = nil,
            _engaged = false,
            _hp = 100,
            _maxHp = 100,
        }
        a.isEngaged = function(self) return self._engaged == true end
        a.getHP = function(self) return self._hp end
        a.getMaxHP = function(self) return self._maxHp end
        a.setHP = function(self, hp)
            self._hp = hp
            rec.ops[#rec.ops + 1] = { tag = 'sethp', actorId = self.actorId, hp = hp, surface = 'roster' }
        end
        a.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        a.changeState = function(self, state)
            rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
        end
        return a
    end

    -- spawnBattleNpcById's live return surface: changeState/setMod/moveTo
    -- only. Anything else called on the fresh handle fails here the way it
    -- crashed onCreate live.
    local function makeSpawnHandle(id, rec)
        local a = { actorId = id, positionX = 0.000, positionY = 0.000, positionZ = 0.000 }
        a.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        a.changeState = function(self, state)
            rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
        end
        a.moveTo = function(self, x, y, z)
            self.positionX, self.positionY, self.positionZ = x, y, z
        end
        return a
    end

    -- Promotes a spawn handle to the roster surface once it joins
    -- area:getMobs(). Mutated in place so identity stays stable across
    -- the onCreate -> onUpdate boundary.
    local function promoteSpawnHandle(a, rec)
        a._engaged = false
        a._hp, a._maxHp = 100, 100
        a.isEngaged = function(self) return self._engaged == true end
        a.getHP = function(self) return self._hp end
        a.getMaxHP = function(self) return self._maxHp end
        a.setHP = function(self, hp)
            self._hp = hp
            rec.ops[#rec.ops + 1] = { tag = 'sethp', actorId = self.actorId, hp = hp, surface = 'roster' }
        end
        return a
    end

    -- Hook-only surface (the starterPlayer handle): setMod in onCreate, the
    -- full-handle setHP/getMaxHP on the fail path, and the CharVar target.
    local function makeHookPlayer(id, rec)
        local h = { actorId = id, _hp = 100, _maxHp = 100 }
        h.sendMessage = function(_self, _logType, _prefix, text)
            rec.ops[#rec.ops + 1] = { tag = 'msg', text = text }
        end
        h.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        h.getHP = function(self) return self._hp end
        h.getMaxHP = function(self) return self._maxHp end
        h.setHP = function(self, hp)
            self._hp = hp
            rec.ops[#rec.ops + 1] = { tag = 'sethp', actorId = self.actorId, hp = hp, surface = 'hook' }
        end
        return h
    end

    local function makeWorld()
        local rec = { ops = {}, spawnIds = {}, directorAdds = {}, questLookups = {} }

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print',
                'error', 'assert', 'pcall', 'xpcall', 'setmetatable',
                'getmetatable', 'rawget', 'rawset', 'rawequal', 'unpack',
            }) do
            env[name] = _G[name]
        end

        local worldManager = {}
        worldManager.spawnBattleNpcById = function(bnpcId, _area)
            assert(type(bnpcId) == 'number',
                'spawnBattleNpcById needs a pinned battle npc id; is battle_npc_spawn.lua regenerated?')
            rec.spawnIds[#rec.spawnIds + 1] = bnpcId
            return makeSpawnHandle(SPAWN_BASE + bnpcId, rec)
        end
        worldManager.changeZone = function(_self, actor, area, level, spawnType, x, y, z, rot, zoneId)
            assert(type(actor) == 'table' and actor.actorId ~= nil,
                'changeZone requires the player handle as its leading argument')
            rec.ops[#rec.ops + 1] =
            {
                tag = 'changeZone',
                actorId = actor.actorId,
                zoneId = zoneId,
                area = area,
                level = level,
                spawnType = spawnType,
                x = x,
                y = y,
                z = z,
                rot = rot,
            }
        end

        env.getWorldMaster = function() return { actorId = WORLD_MASTER_ID } end
        env.getWorldManager = function() return worldManager end
        env.sendSignal = function(name)
            rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
        end
        -- The winner channel: the content script writes the survivor through
        -- the quest definition's CharVar surface on the starter player.
        env.Quest =
        {
            getByQuestId = function(id)
                rec.questLookups[#rec.questLookups + 1] = id
                return
                {
                    setCharVar = function(_self, subject, name, value)
                        rec.ops[#rec.ops + 1] =
                        {
                            tag = 'setCharVar',
                            actorId = subject and subject.actorId,
                            name = name,
                            value = value,
                        }
                    end,
                }
            end,
        }
        env.bahamut =
        {
            messageType = bahamut.messageType,
            gameMessage = bahamut.gameMessage,
            displayName = bahamut.displayName,
            battleNpcSpawn = bahamut.battleNpcSpawn,
            actorId = bahamut.actorId,
            quest = bahamut.quest,
            zone = bahamut.zone,
            modifier = { MINIMUM_HP_LOCK = MINIMUM_HP_LOCK },
            ally =
            {
                engageTarget = function(actor, target)
                    rec.ops[#rec.ops + 1] =
                    {
                        tag = 'engage',
                        actor = actor and actor.actorId,
                        target = target and target.actorId,
                    }
                    -- Mirrors the real engine: engaging latches the actor
                    -- engaged so a repeat tick does not re-fire the pull.
                    if actor then actor._engaged = true end
                end,
            },
        }

        local area = { runId = 1, _players = {}, _mobs = {} }
        area.getPlayers = function(self)
            local i = 0
            return function()
                i = i + 1
                return self._players[i]
            end
        end
        area.getMobs = function(self) return self._mobs end
        area.sendGameMessage = function(_self, owner, id, _logType, param)
            rec.ops[#rec.ops + 1] =
            { tag = 'msg', owner = owner, id = id, param = param }
        end
        area.sendGameMessageLocalizedDisplayName =
            function(_self, owner, id, _logType, displayId)
                rec.ops[#rec.ops + 1] =
                { tag = 'msgLoc', owner = owner, id = id, displayId = displayId }
            end
        area.setQuestPhase = function(_self, questActorId, phase)
            rec.ops[#rec.ops + 1] =
            { tag = 'setphase', questActorId = questActorId, phase = phase }
        end
        area.contentFinished = function(_self)
            rec.ops[#rec.ops + 1] = { tag = 'contentFinished' }
        end

        local chunk, err = loadfile(contentPath)
        assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        local content = chunk()
        assert(type(content) == 'table',
            'content chunk should return a table, got ' .. type(content))
        assert(type(content.onUpdate) == 'function',
            'content should expose onUpdate, got ' .. type(content.onUpdate))

        local hookPlayer = makeHookPlayer(HOOK_ID, rec)
        local director =
        {
            addMember = function(_self, member)
                rec.directorAdds[#rec.directorAdds + 1] = member
            end,
        }

        -- onCreate seeds the run state keyed by the hook player's actorId.
        content.onCreate(hookPlayer, area, director)

        local emerick, merodaulyn
        for i = 1, #rec.directorAdds do
            local m = rec.directorAdds[i]
            if m and m.actorId == EMERICK_ID then emerick = m end

            if m and m.actorId == MERODAULYN_ID then merodaulyn = m end
        end

        assert(emerick, 'onCreate should have spawned and rostered Emerick')
        assert(merodaulyn, 'onCreate should have spawned and rostered Merodaulyn')
        -- Promote the onCreate handles before onUpdate reads them from getMobs().
        promoteSpawnHandle(emerick, rec)
        promoteSpawnHandle(merodaulyn, rec)

        local player = makeActor(PLAYER_ID, rec, 0, 0, 0)
        area._players = { player }
        area._mobs = { emerick, merodaulyn }

        local w =
        {
            content = content,
            env = env,
            rec = rec,
            area = area,
            hookPlayer = hookPlayer,
            director = director,
            player = player,
            emerick = emerick,
            merodaulyn = merodaulyn,
        }
        w.tick = function() content.onUpdate(hookPlayer, area) end
        w.abort = function() content.onAbort(hookPlayer, area, director) end
        return w
    end

    -- Every fail path ejects the same way: 50012, contentFinished, then the
    -- 9-argument changeZone back to the deck door of the ship echo, with the
    -- journal untouched and the starter player healed through the full handle.
    local function assertDeckEjection(w, label)
        local iUnbound = opIndex(w.rec, isMsgId(TEXT_UNBOUND))
        local iFin = opIndex(w.rec, isTag('contentFinished'))
        local iZone = opIndex(w.rec, isTag('changeZone'))
        assert(iUnbound and iFin and iZone,
            label .. ' should record 50012, contentFinished, and changeZone')
        assert(iUnbound < iFin and iFin < iZone,
            label .. ' order must be 50012 -> contentFinished -> changeZone')
        local z = w.rec.ops[iZone]
        assert(z.actorId == HOOK_ID,
            label .. ' must warp the starter player handle')
        assert(z.zoneId == bahamut.zone.RHOTANO_SEA and z.area == 'PrivateAreaMasterPast'
            and z.level == 0 and z.spawnType == 15,
            label .. ' must warp to zone 192 PrivateAreaMasterPast level 0 with spawnType 15')
        assert(approx(z.x, 1821.675) and approx(z.y, 10.352) and approx(z.z, 1814.964)
            and approx(z.rot, 2.288),
            label .. ' must land at the deck door, got '
            .. tostring(z.x) .. ',' .. tostring(z.y) .. ',' .. tostring(z.z) .. ',' .. tostring(z.rot))
        assert(opCount(w.rec, isTag('setphase')) == 0,
            label .. ' never writes the journal: phases[20] re-arms the deck')
        assert(opCount(w.rec, isHookHeal()) == 1,
            label .. ' restores the starter player to full HP through the full handle exactly once')
        assert(opCount(w.rec, isTag('signal')) == 0,
            label .. ' must not send duelFought')
        assert(opCount(w.rec, isTag('setCharVar')) == 0,
            label .. ' records no winner')
    end

    it('onCreate spawns Emerick then Merodaulyn, stances both, locks the player, and rosters four', function()
        local w = makeWorld()
        assert(bahamut.battleNpcSpawn.RHOTANO_SEA.EMERICK_1 == EMERICK_BNPC_ID
            and bahamut.battleNpcSpawn.RHOTANO_SEA.MERODAULYN_1 == MERODAULYN_BNPC_ID,
            'battle_npc_spawn.lua must pin EMERICK 192000 and MERODAULYN 192001')
        assert(#w.rec.spawnIds == 2 and w.rec.spawnIds[1] == EMERICK_BNPC_ID
            and w.rec.spawnIds[2] == MERODAULYN_BNPC_ID,
            'onCreate should spawnBattleNpcById Emerick then Merodaulyn, got '
            .. table.concat(w.rec.spawnIds, ','))

        assert(opCount(w.rec, isChangeState(EMERICK_ID, 2)) == 1
            and opCount(w.rec, isChangeState(MERODAULYN_ID, 2)) == 1,
            'both duelists should be set to hostile battle stance (changeState 2) once')
        assert(opCount(w.rec, isSetMod(HOOK_ID)) == 1,
            'the player should get the MinimumHpLock mod exactly once')
        assert(opCount(w.rec, isSetMod(EMERICK_ID)) == 0
            and opCount(w.rec, isSetMod(MERODAULYN_ID)) == 0,
            'the duelists carry no MinimumHpLock: either one may fall')

        assert(#w.rec.directorAdds == 4,
            'onCreate should director:addMember exactly 4 times, got ' .. #w.rec.directorAdds)
        assert(w.rec.directorAdds[1] == w.hookPlayer, 'member 1 should be the starter player')
        assert(w.rec.directorAdds[2] == w.director, 'member 2 should be the director itself')
        assert(w.rec.directorAdds[3].actorId == EMERICK_ID, 'member 3 should be Emerick')
        assert(w.rec.directorAdds[4].actorId == MERODAULYN_ID, 'member 4 should be Merodaulyn')

        assert(opCount(w.rec, isTag('setphase')) == 0, 'onCreate never writes the journal')
        assert(opCount(w.rec, isTag('signal')) == 0 and opCount(w.rec, isTag('msg')) == 0,
            'onCreate sends nothing and signals nothing')
    end)

    -- Retail duelists stand idle after the banner until the player attacks
    -- one (jyB1iuB-Bkw 00:05:02-00:05:37, cUca7QQpeBY 00:05:44-00:05:54).
    it('the first tick with both duelists present sends the duty banner alone and leaves the duelists idle', function()
        local w = makeWorld()
        w.tick()
        assert(opCount(w.rec, isMsgId(TEXT_BOUND)) == 1,
            'the bound-by-duty banner should fire exactly once')
        assert(opCount(w.rec, isMsgId(TEXT_TIME)) == 0,
            'no time-remaining line rides the banner tick')
        assert(opCount(w.rec, isTag('engage')) == 0,
            'the banner tick must not engage the duelists on each other')
        assert(opCount(w.rec, isTag('msgLoc')) == 0, 'nothing is announced on the banner tick')

        w.tick()
        assert(opCount(w.rec, isMsgId(TEXT_BOUND)) == 1 and opCount(w.rec, isTag('engage')) == 0,
            'a repeat tick re-fires neither the banner nor pulls the idle duelists')
        assert(opCount(w.rec, isTag('signal')) == 0,
            'no outcome should fire while both duelists stand')
    end)

    it('starts the fight when the owner engages a duelist', function()
        local w = makeWorld()
        w.tick()
        w.tick()
        assert(opCount(w.rec, isTag('engage')) == 0, 'no pull fires before the owner attacks')

        w.player._engaged = true
        w.player.target = MERODAULYN_ID
        w.tick()
        assert(opCount(w.rec, isEngage(EMERICK_ID, MERODAULYN_ID)) == 1
            and opCount(w.rec, isEngage(MERODAULYN_ID, EMERICK_ID)) == 1,
            'the owner attacking Merodaulyn engages Emerick on Merodaulyn and Merodaulyn on Emerick once each')
        assert(opCount(w.rec, isTag('engage')) == 2,
            'no other pull rides the fight start')
        assert(opCount(w.rec, isMsgLoc(TEXT_ENGAGED, bahamut.displayName.MERODAULYN)) == 1
            and opCount(w.rec, isTag('msgLoc')) == 1,
            'the fight start announces only the duelist the owner fights')

        w.tick()
        assert(opCount(w.rec, isTag('engage')) == 2 and opCount(w.rec, isTag('msgLoc')) == 1,
            'a later tick neither re-pulls the engaged duelists nor re-announces')
        assert(opCount(w.rec, isTag('signal')) == 0,
            'no outcome should fire while both duelists stand')
    end)

    it('starts the fight after 60 idle seconds', function()
        local w = makeWorld()
        w.tick()
        for _ = 1, IDLE_START_S - 1 do w.tick() end

        assert(opCount(w.rec, isTag('engage')) == 0,
            'no pull fires inside the idle grace after the banner')

        w.tick()
        assert(opCount(w.rec, isEngage(EMERICK_ID, MERODAULYN_ID)) == 1
            and opCount(w.rec, isEngage(MERODAULYN_ID, EMERICK_ID)) == 1
            and opCount(w.rec, isTag('engage')) == 2,
            'the idle grace expiring engages each duelist on the other exactly once')
        assert(opCount(w.rec, isTag('msgLoc')) == 0, 'the idle start is never announced')

        w.tick()
        assert(opCount(w.rec, isTag('engage')) == 2, 'the idle start fires once')
        assert(opCount(w.rec, isTag('signal')) == 0 and opCount(w.rec, isTag('changeZone')) == 0,
            'the idle start neither signals nor ejects')
    end)

    it('re-engages a duelist whose engagement lapses', function()
        local w = makeWorld()
        w.tick()
        w.player._engaged = true
        w.player.target = MERODAULYN_ID
        w.tick()
        w.tick()
        w.emerick._engaged = false
        w.tick()
        assert(opCount(w.rec, isEngage(EMERICK_ID, MERODAULYN_ID)) == 2,
            'a lapsed Emerick should be re-engaged on Merodaulyn')
        assert(opCount(w.rec, isEngage(MERODAULYN_ID, EMERICK_ID)) == 1,
            'a still-engaged Merodaulyn must not be pulled again')
    end)

    it('announces the duelist the player fights exactly once, and never the mutual engage', function()
        local w = makeWorld()
        w.tick()
        w.tick()
        assert(opCount(w.rec, isTag('msgLoc')) == 0,
            'nothing is announced until the player attacks a duelist')

        w.player._engaged = true
        w.player.target = MERODAULYN_ID
        w.tick()
        w.tick()
        assert(opCount(w.rec, isMsgLoc(TEXT_ENGAGED, bahamut.displayName.MERODAULYN)) == 1,
            'attacking Merodaulyn announces "Merodaulyn is engaged." exactly once')
        assert(opCount(w.rec, isTag('msgLoc')) == 1,
            'no other engaged line fires for the same target')

        w.player.target = EMERICK_ID
        w.tick()
        assert(opCount(w.rec, isMsgLoc(TEXT_ENGAGED, bahamut.displayName.EMERICK)) == 1,
            'switching to Emerick announces him once')
        assert(opCount(w.rec, isTag('msgLoc')) == 2,
            'each duelist is announced at most once')
    end)

    it('Merodaulyn falling records DuelWinner 1 before the duelFought signal, pacifies Emerick, and heals the player', function()
        local w = makeWorld()
        w.tick()
        w.player._hp = 40
        w.area._mobs = { w.emerick }
        w.tick()

        assert(opCount(w.rec, isSetCharVar('DuelWinner', 1)) == 1,
            'an Emerick survival should record DuelWinner 1 exactly once')
        assert(opCount(w.rec, isSignal('duelFought')) == 1,
            'duelFought should signal exactly once')
        local iVar = opIndex(w.rec, isSetCharVar('DuelWinner', 1))
        local iSignal = opIndex(w.rec, isSignal('duelFought'))
        assert(iVar < iSignal, 'the winner must be recorded before the waiter is resumed')
        assert(w.rec.ops[iVar].actorId == HOOK_ID,
            'the winner CharVar is written on the starter player handle')
        assert(#w.rec.questLookups == 1 and w.rec.questLookups[1] == NEVER_THE_TWAIN_SHALL_MEET,
            'the winner is written through Quest.getByQuestId(110004)')
        assert(opCount(w.rec, isChangeState(EMERICK_ID, 0)) == 1,
            'the survivor should be pacified (changeState 0) exactly once')
        assert(w.player:getHP() == w.player:getMaxHP(),
            'the player should be restored to full HP for the post-duel scene, got '
            .. tostring(w.player:getHP()))
        assert(opCount(w.rec, isAnyMsg(TEXT_DEFEATED)) == 0,
            'no defeated line fires: retail shows none')
        assert(opCount(w.rec, isTag('setphase')) == 0 and opCount(w.rec, isMsgId(TEXT_UNBOUND)) == 0
            and opCount(w.rec, isTag('contentFinished')) == 0
            and opCount(w.rec, isTag('changeZone')) == 0,
            'the win leaves the ejection to the director waiter')

        local opsBefore = #w.rec.ops
        w.tick()
        w.tick()
        assert(#w.rec.ops == opsBefore,
            'post-win ticks must not record any further ops, went from '
            .. opsBefore .. ' to ' .. #w.rec.ops)
    end)

    it('Emerick falling records DuelWinner 2 and pacifies Merodaulyn', function()
        local w = makeWorld()
        w.tick()
        w.area._mobs = { w.merodaulyn }
        w.tick()

        assert(opCount(w.rec, isSetCharVar('DuelWinner', 2)) == 1,
            'a Merodaulyn survival should record DuelWinner 2 exactly once')
        assert(opCount(w.rec, isSignal('duelFought')) == 1,
            'duelFought should signal exactly once')
        assert(opCount(w.rec, isChangeState(MERODAULYN_ID, 0)) == 1
            and opCount(w.rec, isChangeState(EMERICK_ID, 0)) == 0,
            'only the survivor is pacified')
    end)

    it('ejects the player to the deck if the waiter never resumes within the post-win grace', function()
        local w = makeWorld()
        w.tick()
        w.area._mobs = { w.emerick }
        w.tick()
        for _ = 1, AFTER_WIN_GRACE_S - 1 do w.tick() end

        assert(opCount(w.rec, isMsgId(TEXT_UNBOUND)) == 0 and opCount(w.rec, isTag('changeZone')) == 0,
            'no ejection fires inside the fifteen-minute grace')

        w.tick()
        assert(opCount(w.rec, isMsgId(TEXT_UNBOUND)) == 1 and opCount(w.rec, isTag('contentFinished')) == 1
            and opCount(w.rec, isTag('changeZone')) == 1,
            'the grace expiring ejects the player once')
        local iUnbound = opIndex(w.rec, isMsgId(TEXT_UNBOUND))
        local iFin = opIndex(w.rec, isTag('contentFinished'))
        local iZone = opIndex(w.rec, isTag('changeZone'))
        assert(iUnbound < iFin and iFin < iZone,
            'the grace ejection order must be 50012 -> contentFinished -> changeZone')
        local z = w.rec.ops[iZone]
        assert(z.zoneId == bahamut.zone.RHOTANO_SEA and z.area == 'PrivateAreaMasterPast'
            and approx(z.x, 1821.675) and approx(z.z, 1814.964),
            'the grace ejection lands at the deck door')
        assert(opCount(w.rec, isHookHeal()) == 1,
            'the grace ejection heals through the full handle')
        assert(opCount(w.rec, isSignal('duelFought')) == 1,
            'the grace ejection never re-signals')
        assert(opCount(w.rec, isTag('setphase')) == 0,
            'the grace ejection never writes the journal')

        w.tick()
        w.tick()
        assert(opCount(w.rec, isTag('changeZone')) == 1, 'the grace ejection fires once')
    end)

    it('the thirty-minute limit ejects the player to the deck with no signal, after the 20/10/5 reminders', function()
        local w = makeWorld()
        local checkpoints = { [599] = 0, [600] = 1, [1199] = 1, [1200] = 2, [1499] = 2, [1500] = 3 }
        for i = 1, DUEL_LIMIT_S + 5 do
            w.tick()
            local expected = checkpoints[i]
            if expected ~= nil then
                assert(opCount(w.rec, isMsgId(TEXT_TIME)) == expected,
                    'tick ' .. i .. ' should have sent ' .. expected .. ' reminders, got '
                    .. opCount(w.rec, isMsgId(TEXT_TIME)))
            end

            if i == DUEL_LIMIT_S - 1 then
                assert(opCount(w.rec, isTag('changeZone')) == 0, 'no ejection before the limit')
            end

            if i == DUEL_LIMIT_S then
                assert(opCount(w.rec, isTag('changeZone')) == 1, 'the limit ejects on its own tick')
            end
        end

        assert(opCount(w.rec, isMsgParam(TEXT_TIME, 20)) == 1
            and opCount(w.rec, isMsgParam(TEXT_TIME, 10)) == 1
            and opCount(w.rec, isMsgParam(TEXT_TIME, 5)) == 1,
            'the reminders name 20, 10, and 5 minutes once each')
        local i20 = opIndex(w.rec, isMsgParam(TEXT_TIME, 20))
        local i10 = opIndex(w.rec, isMsgParam(TEXT_TIME, 10))
        local i5 = opIndex(w.rec, isMsgParam(TEXT_TIME, 5))
        assert(i20 < i10 and i10 < i5, 'the reminders count down')
        assert(opCount(w.rec, isTag('changeZone')) == 1 and opCount(w.rec, isMsgId(TEXT_UNBOUND)) == 1
            and opCount(w.rec, isTag('contentFinished')) == 1,
            'the timeout fires once (state.done latches)')
        assertDeckEjection(w, 'the timeout')
    end)

    -- C47H5B_bTwk 00:00:10-00:00:40: a KO'd retail player stayed in the duty
    -- while the duelists resolved it and still received the winner scene.
    it('keeps a pinned owner in the duel', function()
        local w = makeWorld()
        w.tick()
        w.player._engaged = true
        w.player.target = MERODAULYN_ID
        w.tick()
        w.player._hp = 1
        w.tick()
        w.tick()
        assert(opCount(w.rec, isMsgId(TEXT_UNBOUND)) == 0 and opCount(w.rec, isTag('contentFinished')) == 0
            and opCount(w.rec, isTag('changeZone')) == 0 and opCount(w.rec, isHookHeal()) == 0,
            'an owner pinned at the floor is never ejected')
        assert(opCount(w.rec, isTag('signal')) == 0 and opCount(w.rec, isTag('setCharVar')) == 0,
            'the pinned owner decides nothing while both duelists stand')

        w.area._mobs = { w.emerick }
        w.tick()
        assert(opCount(w.rec, isSetCharVar('DuelWinner', 1)) == 1
            and opCount(w.rec, isSignal('duelFought')) == 1,
            'the duelists resolve the duel for the pinned owner')
        assert(w.player:getHP() == w.player:getMaxHP(),
            'the pinned owner is restored to full HP for the winner scene, got '
            .. tostring(w.player:getHP()))
        assert(opCount(w.rec, isTag('changeZone')) == 0,
            'the win still leaves the ejection to the director waiter')
    end)

    it('onAbort fails the duel once and is a no-op after a win', function()
        local w = makeWorld()
        w.tick()
        w.abort()
        assertDeckEjection(w, 'the abort')
        w.abort()
        w.tick()
        assert(opCount(w.rec, isTag('changeZone')) == 1,
            'a second abort or a later tick must not eject again')

        local won = makeWorld()
        won.tick()
        won.area._mobs = { won.emerick }
        won.tick()
        local opsBefore = #won.rec.ops
        won.abort()
        assert(#won.rec.ops == opsBefore, 'an abort after the win records nothing')
    end)

    it('both duelists gone after the banner fails the duel rather than picking a winner', function()
        local w = makeWorld()
        w.tick()
        w.area._mobs = {}
        w.tick()
        assertDeckEjection(w, 'the double loss')
    end)

    it('waits for both duelists before the banner and never signals on a pre-start roster gap', function()
        local w = makeWorld()
        w.area._mobs = { w.emerick }
        w.tick()
        w.tick()
        assert(opCount(w.rec, isMsgId(TEXT_BOUND)) == 0 and opCount(w.rec, isTag('engage')) == 0
            and opCount(w.rec, isTag('signal')) == 0 and opCount(w.rec, isTag('changeZone')) == 0,
            'a pre-start roster gap neither banners, engages, signals, nor ejects')

        w.area._mobs = { w.emerick, w.merodaulyn }
        w.tick()
        assert(opCount(w.rec, isMsgId(TEXT_BOUND)) == 1 and opCount(w.rec, isTag('engage')) == 0,
            'the banner waits for the second duelist and pulls neither')
    end)
end)

describe('starter director walkthrough - Shapeless_Melody (Limsa, Man0l0)', function()
    dofile('scripts/enum/battle_npc_spawn.lua')

    local msq_director = bahamut.test.msq.director
    local makeSandbox = msq_director.makeSandbox
    local loadDirector = msq_director.loadDirector
    local drive = msq_director.drive
    local assertSignalSequence = msq_director.assertSignalSequence
    local callsContain = msq_director.callsContain
    local callsMatch = msq_director.callsMatch

    describe('Shapeless_Melody (Limsa, Man0l0)', function()
        it('yields playerActive -> playerAttack -> tpOver1000 -> weaponskillUsed -> battleComplete', function()
            local env, rec, player, director = makeSandbox()
            local quest = loadDirector(
                'scripts/quests/main_scenario/Limsa_Lominsa/01_Shapeless_Melody.lua', env)
            drive(quest, player, director)
            assertSignalSequence(rec,
                {
                    'playerActive',
                    'playerAttack',
                    'tpOver1000',
                    'weaponskillUsed',
                    'battleComplete',
                },
                'Limsa Shapeless_Melody')
        end)

        for _, discipline in ipairs({ 'isDiscipleOfHand', 'isDiscipleOfLand' }) do
            it(discipline .. ' starters get the action lesson and no weaponskill steps', function()
                local env, rec, player, director = makeSandbox()
                player[discipline] = function() return true end
                drive(loadDirector(
                        'scripts/quests/main_scenario/Limsa_Lominsa/01_Shapeless_Melody.lua', env),
                    player, director)
                assertSignalSequence(rec, { 'playerActive', 'abilityUsed', 'battleComplete' },
                    'Limsa Shapeless_Melody ' .. discipline)
                assert(callsMatch(rec, 'engageContentBattleNpc'), 'the deck cast should still be engaged')
            end)
        end

        it('engages the deck cast by its roster ids once the player attacks', function()
            local env, rec, player, director = makeSandbox()
            drive(loadDirector(
                    'scripts/quests/main_scenario/Limsa_Lominsa/01_Shapeless_Melody.lua', env),
                player, director)

            local deck = bahamut.battleNpcSpawn.RHOTANO_SEA_193
            local rosters = {}
            for _, id in pairs(deck) do
                rosters[tostring(id)] = true
            end

            local engages = 0
            for _, call in ipairs(rec.calls) do
                local actor, target = call:match('^engageContentBattleNpc:(%d+):(%d+)$')
                if actor ~= nil then
                    engages = engages + 1
                    assert(rosters[actor], 'engage actor ' .. actor .. ' is not a deck roster id')
                    assert(target == '0' or rosters[target],
                        'engage target ' .. target .. ' is not a deck roster id')
                end
            end

            assert(engages == 9, 'the deck battle engages nine pairings, got ' .. engages)
            assert(callsContain(rec,
                    'engageContentBattleNpc:' .. deck.STHALMANN_1 .. ':' .. deck.FRENZIED_AURELIA_1),
                'Stahlmann should engage the first aurelia')
            assert(callsContain(rec,
                    'engageContentBattleNpc:' .. deck.FRENZIED_AURELIA_1 .. ':' .. deck.STHALMANN_1),
                'the first aurelia should answer Stahlmann')
            assert(callsContain(rec,
                    'engageContentBattleNpc:' .. deck.FRENZIED_AURELIA_2 .. ':0'),
                'the second aurelia should take the player')
        end)

        it('ends with nextPhase(10), contentFinished, zone-change to 230', function()
            local env, rec, player, director = makeSandbox()
            -- The sandbox player has no HP model of its own; this test patches
            -- one on to reach the shared tutorial's end-of-duty HP restore.
            local hpSet
            player.getMaxHP = function() return 9999 end
            player.setHP = function(_self, hp) hpSet = hp end
            drive(loadDirector(
                    'scripts/quests/main_scenario/Limsa_Lominsa/01_Shapeless_Melody.lua', env),
                player, director)
            assert(hpSet == 9999,
                'Limsa should restore HP to max at the end of the opening duty')
            assert(callsContain(rec, 'nextPhase:10'),
                'Limsa should call quest:nextPhase(10)')
            assert(callsContain(rec, 'contentFinished'),
                'Limsa should call player:getZone():contentFinished()')
            assert(callsMatch(rec,
                    'changeZone:230:PrivateAreaMasterPast'),
                'Limsa should changeZone to zone 230 (PrivateAreaMasterPast)')
        end)
    end)
end)

describe('starter content instances - Limsa', function()
    dofile('scripts/enum/battle_npc_spawn.lua')

    local function makeInstanceSandbox()
        local rec =
        {
            spawns = {},          -- { id, contentArea, actor } in call order
            actorsById = {},      -- battle npc id -> actor handle
            spawnActorCalls = {}, -- contentArea:spawnActor args in call order
            partyAdds = {},       -- currentParty:addMember actorId values in order
            setMods = {},         -- starterPlayer:setMod { mod, val } in order
            storyAllies = {},     -- actors handed to bahamut.ally.applyStoryStats
            directorAdds = {},    -- director:addMember member refs in order
            startContentGroupCalls = 0,
        }

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print',
                'error', 'assert', 'pcall', 'xpcall', 'setmetatable',
                'getmetatable', 'rawget', 'rawset', 'rawequal', 'unpack',
            }) do
            env[name] = _G[name]
        end

        local mockWorldManager = {}
        mockWorldManager.spawnBattleNpcById = function(id, contentArea)
            local actor = { actorId = id }
            rec.spawns[#rec.spawns + 1] = { id = id, contentArea = contentArea, actor = actor }
            rec.actorsById[id] = actor
            return actor
        end

        local mockContentArea = { runId = 1 }
        mockContentArea.spawnActor = function(_self, classId, name, x, y, z, rot)
            local actor = { actorId = classId, name = name }
            rec.spawnActorCalls[#rec.spawnActorCalls + 1] =
            { classId = classId, name = name, x = x, y = y, z = z, rot = rot }
            return actor
        end

        local mockParty = {}
        mockParty.addMember = function(_self, actorId)
            rec.partyAdds[#rec.partyAdds + 1] = actorId
        end

        local starterPlayer = { currentParty = mockParty, actorId = 0x100 }
        starterPlayer.setMod = function(_self, mod, val)
            rec.setMods[#rec.setMods + 1] = { mod = mod, val = val }
        end

        local mockDirector = {}
        mockDirector.addMember = function(_self, member)
            rec.directorAdds[#rec.directorAdds + 1] = member
        end
        mockDirector.startContentGroup = function(_self)
            rec.startContentGroupCalls = rec.startContentGroupCalls + 1
        end

        env.bahamut =
        {
            modifier = { MINIMUM_HP_LOCK = 114 },
            messageType = bahamut.messageType,
            gameMessage = bahamut.gameMessage,
            battleNpcSpawn = bahamut.battleNpcSpawn,
            ally = { applyStoryStats = function(actor) rec.storyAllies[#rec.storyAllies + 1] = actor end },
        }
        env.getWorldManager = function() return mockWorldManager end

        return env, rec, starterPlayer, mockContentArea, mockDirector
    end

    local function loadContentObject(path, env)
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to loadfile ' .. path .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        local contentObject = chunk()
        assert(type(contentObject) == 'table',
            path .. ' should return a content table, got ' .. type(contentObject))
        assert(type(contentObject.onCreate) == 'function',
            path .. ' should expose onCreate, got ' .. type(contentObject.onCreate))
        return contentObject
    end

    describe('Limsa (SimpleContent30002)', function()
        it('spawns the deck battle npcs, parties the allies, and starts the content group', function()
            local env, rec, starterPlayer, contentArea, director = makeInstanceSandbox()
            local contentObject = loadContentObject(
                'scripts/instances/quests/Rhotano_Sea/Shapeless_Melody.lua', env)

            contentObject.onCreate(starterPlayer, contentArea, director)

            local spawnIds = {}
            for i, spawn in ipairs(rec.spawns) do spawnIds[i] = spawn.id end

            assert(#spawnIds == 5
                and spawnIds[1] == 193003 and spawnIds[2] == 193004
                and spawnIds[3] == 193000 and spawnIds[4] == 193001 and spawnIds[5] == 193002,
                'Limsa should spawn its zone-qualified Stahlmann, Yshtola, then mob1..3 rows'
                .. ' in that order, got ' .. table.concat(spawnIds, ','))

            assert(#rec.partyAdds == 2
                and rec.partyAdds[1] == rec.actorsById[193004].actorId
                and rec.partyAdds[2] == rec.actorsById[193003].actorId,
                'Limsa should party-add yshtola then stahlmann')

            assert(#rec.setMods == 1
                and rec.setMods[1].mod == 114 and rec.setMods[1].val == 1,
                'Limsa should set MINIMUM_HP_LOCK to 1')

            assert(#rec.storyAllies == 2,
                'both story allies should get the shared ally stat rules, got ' .. #rec.storyAllies)

            local expectedDirectorAdds =
            {
                starterPlayer,
                director,
                rec.actorsById[193004],
                rec.actorsById[193003],
                rec.actorsById[193000],
                rec.actorsById[193001],
                rec.actorsById[193002],
            }
            assert(#rec.directorAdds == #expectedDirectorAdds,
                'Limsa director roster should have ' .. #expectedDirectorAdds
                .. ' members, got ' .. #rec.directorAdds)
            for i, expected in ipairs(expectedDirectorAdds) do
                assert(rec.directorAdds[i] == expected,
                    'Limsa director roster member #' .. i .. ' mismatch')
            end

            assert(#rec.spawnActorCalls == 0,
                'Limsa spawns real battle npcs, never spawnActor props')

            assert(rec.startContentGroupCalls == 1,
                'Limsa should call director:startContentGroup exactly once')
        end)
    end)

    describe('quest-script content-area handoff', function()
        setup(function()
            dofile('scripts/globals/events.lua')
            dofile('scripts/enum/quest.lua')
            -- The phases declaration names ENpc, icon, and marker members.
            dofile('scripts/enum/quest_icon.lua')
            dofile('scripts/enum/enpc_class.lua')
            dofile('scripts/enum/journal_marker.lua')
        end)

        it('Limsa Exit_Door creates man0l01/SimpleContent30002 and warps to -5,16.35,6,0.5:16', function()
            -- Keep the quest in this test's environment so its global engine
            -- helpers resolve to the fixture stubs below.
            local path = 'scripts/quests/main_scenario/Limsa_Lominsa/01_Shapeless_Melody.lua'
            bahamut._currentLoadingFile = path
            bahamut.questDispatch.clearFromSource(path)
            bahamut.quest.clearFromSource(path)
            bahamut.director.clearFromSource(path)
            local quest = dofile(path)
            bahamut._currentLoadingFile = nil
            local warp = nil
            getWorldManager = function()
                return
                {
                    changeZoneContent = function(_self, _player, _area, x, y, z, rot, spawnType)
                        warp = { x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                    end,
                }
            end
            quest.transition = function(_self, _player, spec)
                assert(spec.prog.from == 0 and spec.prog.to == 5,
                    'handoff fixture should transition Prog 0 -> 5')
                return 'applied'
            end

            local createArgs, director = nil, { startDirector = function() end }
            local contentArea = { getContentDirector = function() return director end }
            local zone =
            {
                createContentArea = function(_self, _player, basePath, contentArg, contentName, directorPath)
                    createArgs =
                    {
                        basePath = basePath,
                        contentArg = contentArg,
                        contentName = contentName,
                        directorPath = directorPath,
                    }
                    return contentArea
                end,
            }
            local activeQuest = {}
            local player =
            {
                getQuest = function() return activeQuest end,
                endEvent = function() end,
                getZone = function() return zone end,
                getCharVar = function() return 0 end,
                addDirector = function() end,
                kickEvent = function() end,
                setLoginDirector = function() end,
            }

            callClientFunction = function() return 1 end

            -- The door's completion sits on its zone table, which is where the
            -- section grammar keeps a completion shared by the zone's NPCs.
            local completion
            for _, section in ipairs(quest.sections or {}) do
                local zoneTable = section[bahamut.zone.RHOTANO_SEA_193]
                local route = zoneTable and zoneTable['Exit_Door']
                local onFinish = route and
                    (type(route) == 'table' and route.onFinish or zoneTable.onFinish)
                local callback = onFinish and onFinish['processEventNewRectAsk']
                if callback then
                    completion = callback
                    break
                end
            end

            assert(completion ~= nil,
                'Limsa Exit_Door route should own processEventNewRectAsk completion')
            completion(player, {}, activeQuest, 'processEventNewRectAsk',
                'coroutineComplete', 1)

            assert(createArgs ~= nil, 'Limsa should call createContentArea')
            assert(createArgs.basePath == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                and createArgs.contentArg == 'man0l01'
                and createArgs.contentName == 'SimpleContent30002'
                and createArgs.directorPath == 'Quest/QuestDirectorMan0l001',
                'Limsa createContentArea args should be man0l01/SimpleContent30002/QuestDirectorMan0l001')

            assert(warp ~= nil, 'Limsa should call changeZoneContent')
            assert(warp.x == -5.000 and warp.y == 16.350 and warp.z == 6.000
                and warp.rot == 0.500 and warp.spawnType == 16,
                'Limsa entry position should be -5,16.35,6,0.5 with spawnType 16')
        end)
    end)
end)

describe('MSQ chain quest entities - Limsa', function()
    setup(function()
        dofile('scripts/enum/quest.lua')
    end)

    local CHAIN =
    {
        {
            path = 'scripts/quests/main_scenario/Limsa_Lominsa/02_Treasures_of_the_Main.lua',
            name = 'TREASURES_OF_THE_MAIN',
            director = 'Quest/QuestDirectorMan0l101',
        },
        {
            path = 'scripts/quests/main_scenario/Limsa_Lominsa/03_Legends_Adrift.lua',
            name = 'LEGENDS_ADRIFT',
        },
        {
            path = 'scripts/quests/main_scenario/Limsa_Lominsa/04_Never_the_Twain_Shall_Meet.lua',
            name = 'NEVER_THE_TWAIN_SHALL_MEET',
            director = 'Quest/QuestDirectorMan2l001',
        },
    }

    for _, c in ipairs(CHAIN) do
        it(c.path .. ' registers and declares its phases', function()
            local id = bahamut.quest._byName[c.name]
            assert(id ~= nil,
                'enum bahamut.quest.' .. c.name .. ' should be defined')

            local quest = loadFixtureScript(c.path)
            assert(quest.questId == id,
                'entity questId should be ' .. tostring(id)
                .. ', got ' .. tostring(quest.questId))
            assert(rawequal(Quest.getByQuestId(id), quest),
                'entity should register under getByQuestId(' .. tostring(id) .. ')')
            assert(quest.directorClassPath == c.director,
                'directorClassPath should be ' .. tostring(c.director)
                .. ', got ' .. tostring(quest.directorClassPath))
            -- The phase numbers themselves are read at their use sites, so
            -- the declaration surface a fixture can assert is the phase table.
            assert(type(rawget(quest, 'phases')) == 'table',
                c.path .. ' should declare its per-phase ENpc and marker table')
        end)
    end
end)

describe('MSQ opener -> chain quest hand-off - Limsa', function()
    it('Limsa exit replaces Shapeless Melody (110001) with Man0l1 (110002)', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 230,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 1,
                quests = { { id = 110001, phase = 10 } },
            })
        p.player:seedCharVar('Quest[110001]Prog', 10)
        p:trigger(0xA0FC0002, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent020_9')
        p:assertHasQuest(110001):assertNoQuest(110002)
        p:advanceEvent(1)
            :expectSucceeded()
            :expectDelegatedEvent('processEvent010')
        p:assertNoQuest(110001):assertHasQuest(110002)
        p:assertZone(230):assertPrivateAreaType(1)
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertZone(133):assertPrivateAreaType(2)
    end)
end)

describe('Limsa migration transitions', function()
    local cases =
    {
        {
            name = 'Shapeless Melody content start',
            id = 110001,
            path = 'scripts/quests/main_scenario/Limsa_Lominsa/01_Shapeless_Melody.lua',
            milestone = 'content:start',
            from = 0,
            to = 5,
            cause = 'coroutineComplete',
        },
        {
            name = 'Treasures of the Main escort completion',
            id = 110002,
            path = 'scripts/quests/main_scenario/Limsa_Lominsa/02_Treasures_of_the_Main.lua',
            milestone = 'escort:complete',
            from = 50,
            to = 55,
            cause = 'coroutineComplete',
        },
        {
            name = 'Legends Adrift final completion',
            id = 110003,
            path = 'scripts/quests/main_scenario/Limsa_Lominsa/03_Legends_Adrift.lua',
            milestone = 'completion:event',
            from = 122,
            to = 123,
            cause = 'eventFinish',
        },
        {
            name = 'Never the Twain duel completion',
            id = 110004,
            path = 'scripts/quests/main_scenario/Limsa_Lominsa/04_Never_the_Twain_Shall_Meet.lua',
            milestone = 'duel:outcome',
            from = 20,
            to = 35,
            cause = 'coroutineComplete',
        },
    }

    local function loadQuest(case)
        local existing = Quest.getByQuestId(case.id)
        if existing ~= nil then return existing end

        local chunk, err = loadfile(case.path)
        assert(chunk, 'failed to load ' .. case.path .. ': ' .. tostring(err))
        return chunk()
    end

    for _, case in ipairs(cases) do
        it(case.name .. ' forwards the exact transition result', function()
            local quest = loadQuest(case)
            assert(type(quest.getProg) == 'function',
                case.name .. ' must expose namespaced Prog polling')
            assert(type(quest.canCompleteQuest) == 'function',
                case.name .. ' must expose objective polling')

            local expected =
            {
                milestone = case.milestone,
                prog = { from = case.from, to = case.to },
                journal = { phase = case.to },
                cause = case.cause,
            }
            local owned =
            {
                transition = function(_self, spec)
                    assert(spec.milestone == expected.milestone,
                        case.name .. ' milestone mismatch')
                    assert(spec.prog.from == expected.prog.from
                        and spec.prog.to == expected.prog.to,
                        case.name .. ' Prog transition mismatch')
                    assert(spec.journal.phase == expected.journal.phase,
                        case.name .. ' journal phase mismatch')
                    assert(spec.cause == expected.cause,
                        case.name .. ' fixed cause mismatch')
                    return 'applied'
                end,
            }
            local player =
            {
                getQuest = function(_self, id)
                    assert(id == case.id, case.name .. ' quest id mismatch')
                    return owned
                end,
            }
            -- A completion milestone pays its declared reward through the
            -- transition layer, which the mock player cannot bank.
            local savedQuestReward = bahamut.questReward
            bahamut.questReward = { grant = function() end }
            local result = quest:transition(player, expected)
            bahamut.questReward = savedQuestReward
            assert(result == 'applied',
                case.name .. ' transition should report applied')
        end)
    end
end)

describe('Limsa arrival boundaries', function()
    local cases =
    {
        {
            name = 'Man0l1_Seq000_Blocker1',
            event = 'processTtrBlkNml002',
            x = -448.027,
            y = 43.000,
            z = 162.529,
            returnX = -448.171,
            returnZ = 172.497,
        },
        {
            name = 'Man0l1_Seq000_Blocker2',
            event = 'processTtrBlkNml001',
            x = -476.811,
            y = 40.000,
            z = 203.892,
            returnX = -466.673,
            returnZ = 200.142,
        },
    }

    local function floatAt(payload, offset)
        local b0, b1, b2, b3 = payload[offset + 1], payload[offset + 2], payload[offset + 3], payload[offset + 4]
        local sign = (b3 >= 128) and -1 or 1
        local exponent = ((b3 % 128) * 2) + math.floor(b2 / 128)
        local mantissa = ((b2 % 128) * 65536) + (b1 * 256) + b0
        if exponent == 0 and mantissa == 0 then
            return 0.0
        end

        return sign * (1 + mantissa / 8388608) * 2 ^ (exponent - 127)
    end

    -- The last SetActorPosition is where the bounce left the player.
    local function lastMove(result)
        local move = nil
        for index = 1, #result.clientSends do
            if result.clientSends[index].opcode == 0x00CE then
                move = result.clientSends[index]
            end
        end

        assert(move ~= nil, 'the bounce should send a SetActorPosition packet')
        return floatAt(move.payload, 8), floatAt(move.payload, 16)
    end

    for _, case in ipairs(cases) do
        it(case.name .. ' plays its boundary event and returns inside the Wench', function()
            local p = bahamut.test.walkthrough.start(
                {
                    zoneId = bahamut.zone.LIMSA_LOMINSA,
                    x = case.x,
                    y = case.y,
                    z = case.z,
                    privateArea = 'PrivateAreaMasterPast',
                    privateAreaType = 2,
                    quests = { { id = bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN, phase = 0 } },
                })
            local blocker = p.app:scriptActorId(bahamut.zone.LIMSA_LOMINSA,
                case.name, 'PrivateAreaMasterPast', 2)
            assert(blocker ~= 0, 'the arrival boundary must resolve from its production placement')
            -- The row must reach the registry before its push circle can arm.
            p:assertQuestEnpc(bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN,
                bahamut.enpcClass.ULDAH_EXIT_TRIGGER, bahamut.questIcon.HIDE)
            p:trigger(blocker, 'pushDefault', 'push'):expectSucceeded()
                :expectDelegatedEvent(case.event)
            p:advanceEvent():expectSucceeded():expectEnd():expectOpcode(0x00CE)
            local x, z = lastMove(p.last)
            assert(math.abs(x - case.returnX) < 0.01 and math.abs(z - case.returnZ) < 0.01,
                'expected the return point ' .. case.returnX .. ', ' .. case.returnZ
                .. ', got ' .. x .. ', ' .. z)
            -- Landing inside the push radius would replay the boundary at once.
            local distance = math.sqrt((x - case.x) ^ 2 + (z - case.z) ^ 2)
            assert(distance > 6, 'the return point must clear the push radius, got ' .. distance)
            p:assertZone(bahamut.zone.LIMSA_LOMINSA):assertPrivateArea('PrivateAreaMasterPast', 2)
            p:assertPhase(bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN, 0)
        end)
    end
end)
